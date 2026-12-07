#pragma once

#include <JuceHeader.h>

/*  How TABAN prints and reads its values. One place, used by the parameters themselves (so the host's device view and
    automation lane show the same strings as the panel) and by the panel's type-in boxes.

      target  -18.0 dBFS     lift / cut  12.0 dB     speed  250 ms / 1.20 s     output  +1.5 dB

    The readers take what the printers write, a bare number, either minus sign and a comma for the decimal point.
    Text with no number in it gives back the fallback the caller passes (the host never sees NaN).
*/
namespace taban::ptext
{
inline const juce::String& minus() { static const juce::String m (juce::CharPointer_UTF8 ("\xe2\x88\x92")); return m; }

inline juce::String normalised (juce::String s)
{
    return s.replace (minus(), "-")
            .replace (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")), "-")
            .replace (",", ".")
            .trim().toLowerCase();
}

/** First number in the text; `unit` gets the letters after it. False when there is no number. */
inline bool number (const juce::String& raw, double& value, juce::String& unit)
{
    const auto s = normalised (raw);
    const int start = s.indexOfAnyOf ("+-.0123456789");
    if (start < 0) return false;
    int i = start;
    if (s[i] == '+' || s[i] == '-') ++i;
    int digits = 0; bool dot = false;
    while (i < s.length() && (juce::CharacterFunctions::isDigit (s[i]) || (s[i] == '.' && ! dot)))
    {
        if (s[i] == '.') dot = true; else ++digits;
        ++i;
    }
    if (digits == 0) return false;
    value = s.substring (start, i).getDoubleValue();
    unit = s.substring (i).removeCharacters (" ");
    return true;
}

inline juce::String db (float v, const juce::String& unit, bool signedPlus = false)
{
    const auto mag = juce::String (std::abs (v), 1);
    const juce::String sign = v < -0.049f ? minus() : (signedPlus && v > 0.049f ? juce::String ("+") : juce::String());
    return sign + mag + " " + unit;
}

inline float parseDb (const juce::String& t, float fallback)
{
    double v; juce::String u;
    return number (t, v, u) ? (float) v : fallback;
}

inline juce::String range (float v) { return juce::String (v, 1) + " dB"; }

inline float parseRange (const juce::String& t, float fallback)
{
    double v; juce::String u;
    return number (t, v, u) ? (float) std::abs (v) : fallback;
}

inline juce::String time (float ms)
{
    return ms < 999.5f ? juce::String (juce::roundToInt (ms)) + " ms" : juce::String (ms / 1000.0f, 2) + " s";
}

/** "250", "250 ms", "0.25 s", "1.2s": a bare number is milliseconds. */
inline float parseTime (const juce::String& t, float fallback)
{
    double v; juce::String u;
    if (! number (t, v, u)) return fallback;
    return (float) (u.startsWith ("s") || u.startsWith ("sec") ? v * 1000.0 : v);
}
} // namespace taban::ptext
