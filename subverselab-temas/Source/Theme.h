#pragma once

#include <JuceHeader.h>
#include "BinaryData.h"

// TEMAS's own look: a machine with a face. Black chipped plates with cream print, bone for what is pressed, dark glass with
// amber letters for what is read, and heat: everything that is live glows orange. The solid things are rendered pictures
// (tools/blender, tools/build_panel_atlas.py); the plug-in draws print, letters and light.
namespace Theme
{
    const juce::Colour background { 0xff0b0a0a };
    const juce::Colour print      { 0xffece2ca };
    const juce::Colour printMuted { 0xffa99f89 };
    const juce::Colour ink        { 0xff1b110a };
    const juce::Colour hot        { 0xffff5a1f };
    const juce::Colour hotCore    { 0xffffe0bd };
    const juce::Colour spark      { 0xffbfe6ff };
    const juce::Colour screen     { 0xff0d0705 };
    const juce::Colour screenText { 0xffff9d63 };
    const juce::Colour screenDim  { 0xffb0643c };
    const juce::Colour screenHi   { 0xffffefe2 };
    const juce::Colour screenRow  { 0xff2b130a };

    // The faces are compiled into the plugin (Assets/Fonts), so the panel reads the same on every machine.
    struct Faces
    {
        juce::Typeface::Ptr bold    = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosbold_otf, BinaryData::texgyreherosbold_otfSize);
        juce::Typeface::Ptr regular = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosregular_otf, BinaryData::texgyreherosregular_otfSize);
        juce::Typeface::Ptr mono    = juce::Typeface::createSystemTypefaceFor (BinaryData::DejaVuSansMonoBold_ttf, BinaryData::DejaVuSansMonoBold_ttfSize);
    };
    inline juce::Font face (const juce::Typeface::Ptr& tf, float h) { return juce::Font (juce::FontOptions (tf).withHeight (h)); }
    inline juce::Font bold (float h)    { juce::SharedResourcePointer<Faces> f; return face (f->bold, h); }
    inline juce::Font regular (float h) { juce::SharedResourcePointer<Faces> f; return face (f->regular, h); }
    inline juce::Font mono (float h)    { juce::SharedResourcePointer<Faces> f; return face (f->mono, h); }
}
