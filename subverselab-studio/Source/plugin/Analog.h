// The parts of the rooms (doors): photoreal switches, selectors, step keys (Assets/Panel/seq/*.png) on warm graphite modules
// drawn in code (drawModernRoom), placed from Assets/Panel/doors.json, like the front is placed from layout_v5.json.
// A bat-lever switch, a chicken-head selector, a step key (off / on / accent) and a step LED. Each part that drives a host
// parameter is a gesture to the host and follows the parameter (preset loads, automation, slot changes).
#pragma once
#include "Ui.h"

namespace jfui
{
const juce::var& doorsLayout();
/** the 2.0 palette (owner 28 Nov, 8 Dec: one language across the device): graphite panels, hairline borders, the device's green for
    anything lit */
struct Modern
{
    inline static const juce::Colour bg = juce::Colour (0xff1d1c1b), panel = juce::Colour (0xff272625), panelHi = juce::Colour (0xff302f2d),
        line = juce::Colour (0xff3d3b39), lineHi = juce::Colour (0xff4d4a47), label = juce::Colour (0xffd8d2c5),
        labelDim = juce::Colour (0xff8d8a86), well = juce::Colour (0xff141313);   // owner 8 Dec: out of the dark, warm graphite
};
/** a room (doors.json name): its modules, screens, titles and prints (AnalogDoor.cpp) */
/** the preset list and SAVE's windows in the same graphite, in the embedded font (owner 22 Dec: "yalnız preset listesi ve save penceresi
    grafit olsun"); since the lead's word of the same day every list and window of the panel (graphite() in Ui.h) */
struct FrontLook : juce::LookAndFeel_V4
{
    FrontLook();
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    void drawResizableFrame (juce::Graphics&, int, int, const juce::BorderSize<int>&) override {}   // JUCE's second frame round a list inside a window
    void drawAlertBox (juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>& textArea, juce::TextLayout&) override;
    juce::Font getAlertWindowTitleFont() override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowFont() override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override;
};
void drawModernRoom (juce::Graphics&, const juce::String& name, juce::Rectangle<float> bounds);
/** the parts of a room, for the rooms that place themselves (FX RACK, SCORE): the ground with its frame, a module with its title and
    the thin green rule under it, a screen's well, a printed word (y = the middle of its line) */
void roomGround (juce::Graphics&, juce::Rectangle<float> bounds);
void roomFrame (juce::Graphics&, juce::Rectangle<float> bounds);
void roomModule (juce::Graphics&, juce::Rectangle<float>, const juce::String& title = {}, bool rule = true);
void roomWell (juce::Graphics&, juce::Rectangle<float>);
enum class RoomPrint { title, head, label };
void roomPrint (juce::Graphics&, const juce::String& text, float x, float y, RoomPrint kind, float size, juce::Justification);
const juce::Image& partImage (const juce::String& name);          // "switch_up", "led_on", "step_acc", "chicken", ...
juce::Rectangle<int> partBox (const juce::var& c, float d);        // a square of side d (plus room for the shadow) at c

/** a bat-lever toggle: 2 positions (up / down) or 3 (up / mid / down). Every click moves the lever: 2 positions toggle,
    3 positions step mid -> up -> down -> mid. Bound to a host parameter (value index per position) or to plain callbacks. */
class BatSwitch : public juce::Component, public juce::SettableTooltipClient
{
public:
    BatSwitch (JingFangProcessor&, const juce::String& paramId, int positions, int upValue, int downValue, int midValue);
    BatSwitch (std::function<int()> get, std::function<void (int)> set, int positions);   // 0 = down, 1 = mid, 2 = up
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    int position() const;                                          // 0 down, 1 mid, 2 up
    juce::RangedAudioParameter* parameter() const noexcept { return param; }
private:
    void setPosition (int);
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    std::function<int()> getter;
    std::function<void (int)> setter;
    int positions = 2, upV = 1, downV = 0, midV = -1;
};

/** a chicken-head rotary selector for a choice parameter: the choices are printed around it on the plate (-135..+135
    degrees); click steps clockwise, Shift+click or the wheel steps back, drag turns it */
class ChickenSelector : public juce::Component, public juce::SettableTooltipClient
{
public:
    ChickenSelector (JingFangProcessor&, const juce::String& paramId, int count);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    int index() const;
    juce::RangedAudioParameter* parameter() const noexcept { return param; }
private:
    void setIndex (int);
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    int count = 2, dragFrom = 0;
    bool dragged = false;
};

/** a step key: 2 states (off / on, green window) or 3 (off / on / accent, red window); click cycles, drag paints the state
    of the first key across its neighbours (keys that share a parent and a row) */
class StepKey : public juce::Component, public juce::SettableTooltipClient
{
public:
    StepKey (JingFangProcessor&, const juce::String& paramId, int states);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    int state() const;
    void setState (int);
    juce::String paramId() const { return param != nullptr ? param->getParameterID() : juce::String(); }
    juce::RangedAudioParameter* parameter() const noexcept { return param; }
    bool playing = false;                                          // the playhead is on this step (a brighter window)
    std::function<void()> onLit;                                   // called when a click turns this step on
    std::function<void()> onPress;                                 // called on every press (the 2.0 DRUM room: picks the edit lane's track)
    // 2.0 DRUM room: the step's roll, pitch offset and slide, drawn on the pad (null = a plain step key)
    juce::RangedAudioParameter* rollP = nullptr;
    juce::RangedAudioParameter* noteP = nullptr;
    juce::RangedAudioParameter* slideP = nullptr;
private:
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    int states = 2;
    static int paintState;
};

/** a step LED (red when the playhead is on its step) */
class StepLed : public juce::Component
{
public:
    StepLed() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
    bool lit = false;
};

/** the photoreal knob for a value that is not a host parameter (the Tuning Lab's own values): same drawing as Knob */
class ValueKnob : public juce::Component, public juce::SettableTooltipClient
{
public:
    float value = 0, lo = 0, hi = 1, def = 0;
    std::function<void (float)> onChange;
    std::function<juce::String (float)> format;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { from = value; hover = true; dragging = true; }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = false; repaint(); }
    bool dragging = false;
    void mouseDoubleClick (const juce::MouseEvent&) override { set (def); }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void set (float v) { value = juce::jlimit (lo, hi, v); if (onChange) onChange (value); repaint(); }
private:
    float from = 0;
    bool hover = false;
};
} // namespace jfui
