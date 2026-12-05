#pragma once

#include <JuceHeader.h>
#include "BinaryData.h"

// ALEV 2.0.0 palette: a charcoal console (owner, 5 Dec 2026: no green background), cream silkscreen, gold accents, and the
// heat scale of the ember. The typefaces are compiled in (Assets/Fonts). Lettering after the owner's reference (5 Dec 2026,
// a high-end rack unit): Oswald, a narrow grotesque, for the panel legends; Cinzel, Roman serif capitals drawn narrow, for
// the name; TeX Gyre Heros for the hover and help text; DejaVu Sans Mono for values. No system font name is used.
namespace Theme
{
    const juce::Colour frame      { 0xff080808 };   // outside the strips, the seams
    const juce::Colour rail       { 0xff0c0c0c };   // the foot rail
    const juce::Colour gold       { 0xffC5A059 };
    const juce::Colour goldDim    { 0xff7d6638 };
    const juce::Colour ink        { 0xffF2EFE7 };   // silkscreen cream
    const juce::Colour inkDim     { 0xff9b978f };   // secondary legends
    const juce::Colour slot       { 0xff030303 };
    const juce::Colour vuInk      { 0xff2a2622 };   // print on the VU face
    const juce::Colour vuRed      { 0xff8B1A2B };   // the VU's over-zero arc (burgundy, the ember's own colour)

    // Heat scale: deep burgundy (0) -> burgundy -> ember -> hot core (1).
    const juce::Colour heat0 { 0xff5A0F1E };
    const juce::Colour heat1 { 0xff8B1A2B };
    const juce::Colour heat2 { 0xffD9572B };
    const juce::Colour heat3 { 0xffF4A259 };

    inline juce::Colour heat (float t) noexcept
    {
        t = juce::jlimit (0.0f, 1.0f, t) * 3.0f;
        if (t < 1.0f) return heat0.interpolatedWith (heat1, t);
        if (t < 2.0f) return heat1.interpolatedWith (heat2, t - 1.0f);
        return heat2.interpolatedWith (heat3, t - 2.0f);
    }

    struct Faces
    {
        juce::Typeface::Ptr bold    = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosbold_otf, BinaryData::texgyreherosbold_otfSize);
        juce::Typeface::Ptr regular = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosregular_otf, BinaryData::texgyreherosregular_otfSize);
        juce::Typeface::Ptr narrow  = juce::Typeface::createSystemTypefaceFor (BinaryData::OswaldRegular_ttf, BinaryData::OswaldRegular_ttfSize);
        juce::Typeface::Ptr roman   = juce::Typeface::createSystemTypefaceFor (BinaryData::CinzelBold_ttf, BinaryData::CinzelBold_ttfSize);
        juce::Typeface::Ptr mono    = juce::Typeface::createSystemTypefaceFor (BinaryData::DejaVuSansMonoBold_ttf, BinaryData::DejaVuSansMonoBold_ttfSize);
    };

    inline juce::Font face (const juce::Typeface::Ptr& tf, float em) { return juce::Font (juce::FontOptions (tf).withPointHeight (em)); }
    inline juce::Font legendEm (float em) { juce::SharedResourcePointer<Faces> f; return face (f->narrow, em); }
    inline juce::Font nameEm (float em)   { juce::SharedResourcePointer<Faces> f; return face (f->roman, em); }
    inline juce::Font textEm (float em)   { juce::SharedResourcePointer<Faces> f; return face (f->regular, em); }
    inline juce::Font monoEm (float em)   { juce::SharedResourcePointer<Faces> f; return face (f->mono, em); }
}
