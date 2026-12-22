// NOT the released panel: a stand-in, because session10 (tests/session10.cpp) needs only the sound of 1.0.0. The panel of 1.0 is in docs/v1_panel.
#pragma once
#include "PluginProcessor.h"
struct SedaEditor : juce::GenericAudioProcessorEditor { explicit SedaEditor (SedaAudioProcessor& p) : juce::GenericAudioProcessorEditor (p) {} };
