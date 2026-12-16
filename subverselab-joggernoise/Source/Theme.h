#pragma once

#include <JuceHeader.h>
#include "BinaryData.h"

/*  JOGGERNOISE has its own look, outside the family's green plate (owner 16 Dec 2026: "ne zaman çıkacağız bu aile
    tipografisinden"): a mid-80s sports personal stereo as it looked new in the shop. Sunflower ABS body, black rubber
    control pads, a smoked window, white print on rubber, black print on the body, one red lamp. Condensed sport lettering.
    Type: the embedded fonts only (Windows lacks system ones). */
namespace Theme
{
    const juce::Colour body      { 0xfff4c12c };   // sunflower ABS
    const juce::Colour bodyLight { 0xfff9d55a };
    const juce::Colour bodyDeep  { 0xffd9a516 };
    const juce::Colour seam      { 0xffa97c0a };
    const juce::Colour rubber    { 0xff1c1c1d };
    const juce::Colour rubberHi  { 0xff2c2c2e };
    const juce::Colour glass     { 0xff1d2124 };
    const juce::Colour print     { 0xfff4f1ea };   // white print on rubber
    const juce::Colour printDim  { 0xffa6a6a8 };
    const juce::Colour ink       { 0xff141414 };   // black print on the body
    const juce::Colour lamp      { 0xffe0283c };
    const juce::Colour accent    { 0xfff4c12c };   // the body colour, used on rubber and glass

    struct Faces
    {
        juce::Typeface::Ptr sport   = juce::Typeface::createSystemTypefaceFor (BinaryData::OswaldBold_ttf, BinaryData::OswaldBold_ttfSize);
        juce::Typeface::Ptr regular = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosregular_otf, BinaryData::texgyreherosregular_otfSize);
        juce::Typeface::Ptr bold    = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosbold_otf, BinaryData::texgyreherosbold_otfSize);
        juce::Typeface::Ptr mono    = juce::Typeface::createSystemTypefaceFor (BinaryData::DejaVuSansMonoBold_ttf, BinaryData::DejaVuSansMonoBold_ttfSize);
    };
    inline juce::Font face (const juce::Typeface::Ptr& tf, float px) { return juce::Font (juce::FontOptions (tf).withHeight (px)); }
    inline juce::Font sport (float px) { juce::SharedResourcePointer<Faces> f; return face (f->sport, px); }
    inline juce::Font label (float px) { juce::SharedResourcePointer<Faces> f; return face (f->bold, px); }
    inline juce::Font fine (float px)  { juce::SharedResourcePointer<Faces> f; return face (f->regular, px); }
    inline juce::Font mono (float px)  { juce::SharedResourcePointer<Faces> f; return face (f->mono, px); }
}
