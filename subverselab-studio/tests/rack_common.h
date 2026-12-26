// rack_capture / rack_render: shared bits. A .rackstate file = which plug-in (its PluginDescription XML) + its saved state.
// Reason Rack Plugin is only a local measurement reference (SPEC "Reason as the reference"): nothing it renders is shipped or copied.
#pragma once
#include <JuceHeader.h>

namespace rack
{
inline const char* const kMagic = "RACKSTATE1";
inline juce::File defaultPlugin (bool au)
{
    return au ? juce::File ("/Library/Audio/Plug-Ins/Components/Reason Rack Plugin.component")
              : juce::File ("/Library/Audio/Plug-Ins/VST3/Reason Rack Plugin.vst3");
}
inline void addFormats (juce::AudioPluginFormatManager& fm) { fm.addFormat (new juce::VST3PluginFormat()); fm.addFormat (new juce::AudioUnitPluginFormat()); }

inline bool findDescription (juce::AudioPluginFormatManager& fm, const juce::File& bundle, juce::PluginDescription& out, juce::String& err)
{
    for (auto* f : fm.getFormats())
    {
        juce::OwnedArray<juce::PluginDescription> found;
        f->findAllTypesForFile (found, bundle.getFullPathName());
        if (! found.isEmpty()) { out = *found[0]; return true; }
    }
    err = "no plug-in found at " + bundle.getFullPathName();
    return false;
}

inline bool save (const juce::File& f, const juce::PluginDescription& d, const juce::MemoryBlock& state)
{
    f.deleteFile();
    juce::FileOutputStream os (f);
    if (! os.openedOk()) return false;
    os.writeString (kMagic);
    os.writeString (d.createXml()->toString());
    os.writeInt64 ((juce::int64) state.getSize());
    os.write (state.getData(), state.getSize());
    return true;
}

inline bool load (const juce::File& f, juce::PluginDescription& d, juce::MemoryBlock& state)
{
    juce::FileInputStream is (f);
    if (! is.openedOk() || is.readString() != kMagic) return false;
    auto xml = juce::XmlDocument::parse (is.readString());
    if (xml == nullptr || ! d.loadFromXml (*xml)) return false;
    const auto n = (size_t) is.readInt64();
    state.setSize (n);
    return is.read (state.getData(), (int) n) == (int) n;
}
}
