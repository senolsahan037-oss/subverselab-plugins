// The hover line (interface signature, owner 20 Nov 2026; the look approved 22 Dec 2026): while the pointer rests on a control, one
// line at the panel's bottom left says its name, the value it has now and what it does. Drawn inside the panel on a small graphite
// plate and gone when the pointer leaves; never a floating tooltip window, never a change of the window's size.
#pragma once
#include "Ui.h"

namespace jfui
{
struct HoverText
{
    juce::String head, text;                 // "CUTOFF  750 Hz", "the filter's corner: turn it down for a darker sound"
    bool empty() const { return head.isEmpty() && text.isEmpty(); }
    bool operator== (const HoverText& o) const { return head == o.head && text == o.text; }
};

/** a component with more than one zone (the keyboard, the cable room, the pattern editor) says itself what is under the pointer,
    as "NAME VALUE: what it does"; empty: nothing there */
struct HoverZones
{
    virtual ~HoverZones() = default;
    virtual juce::String hoverText (juce::Point<int>) const = 0;
};

/** a parameter's name on the line and what it does (one table for every control: HoverLine.cpp); empty: not in the table */
HoverText hoverOf (const juce::String& paramId);

class HoverLine : public juce::Component
{
public:
    static constexpr int kShadow = 6;        // room around the plate for its shadow: the bounds are the plate's place, that much larger
    HoverLine() { setInterceptsMouseClicks (false, false); }
    /** what the pointer is on, asked on every tick, so the value follows a knob that turns; nullptr: nothing, the line goes away */
    void show (juce::Component* under, juce::Point<int> at) { set (under != nullptr ? of (*under, at) : HoverText()); }
    /** a component's own line, else that of the first parent that has one */
    static HoverText of (juce::Component&, juce::Point<int> at);
    /** "NAME VALUE: what it does" in two parts; a text without a name keeps `name` */
    static HoverText split (const juce::String& line, const juce::String& name = {});
    const HoverText& shown() const noexcept { return now; }
    static float widthOf (const HoverText&);                  // the plate's width for a line (it never gets longer than its place)
    void paint (juce::Graphics&) override;
private:
    void set (HoverText);
    HoverText now;
};
} // namespace jfui
