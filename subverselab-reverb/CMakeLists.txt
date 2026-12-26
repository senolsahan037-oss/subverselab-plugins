cmake_minimum_required(VERSION 3.22)

# Release builds run natively on Apple Silicon and Intel Macs.
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()

# Oldest macOS the release supports (Big Sur, the first with Apple Silicon).
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

project(Kubbe VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ON from 1.1.0: an unlicensed plugin shows the activation card and passes the
# audio through untouched (no demo mode). 1.0.x shipped with this OFF. Build with
# -DSVL_LICENSING=OFF only for a plugin that must carry no licence checks, network
# calls or licence files at all.
option(SVL_LICENSING "Build the Lemon Squeezy / SVL licence-activation gate into the plugin" OFF)   # 1.1.0 ships ungated like 1.0.2 (2026-10-12)

# JUCE is fetched by CMake. To build offline against a checkout already on
# disk, pass -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE.
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.1
)
FetchContent_MakeAvailable(JUCE)

# -DSVL_COPY_PLUGINS=OFF builds the bundles without installing them into ~/Library/Audio/Plug-Ins (default ON = unchanged).
option(SVL_COPY_PLUGINS "Copy the built plug-ins into the user plug-in folders after the build (macOS)" ON)

# AU is macOS-only; Windows builds VST3 + Standalone. COPY_PLUGIN_AFTER_BUILD
# is also macOS-only so CI on Windows doesn't try to copy into system plugin
# folders it doesn't have permission for.
if(APPLE)
    set(SVL_KUBBE_FORMATS Standalone VST3 AU)
    set(SVL_KUBBE_COPY_AFTER_BUILD ${SVL_COPY_PLUGINS})
else()
    set(SVL_KUBBE_FORMATS Standalone VST3)
    set(SVL_KUBBE_COPY_AFTER_BUILD FALSE)
endif()

juce_add_plugin(Kubbe
    COMPANY_NAME "SubverseLab"
    PLUGIN_MANUFACTURER_CODE Svlb
    PLUGIN_CODE Kbbe
    PLUGIN_NAME "KUBBE"
    PRODUCT_NAME "KUBBE"
    BUNDLE_ID com.subverselab.kubbe
    VERSION "1.2.0"
    FORMATS ${SVL_KUBBE_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD ${SVL_KUBBE_COPY_AFTER_BUILD}
    VST3_CATEGORIES Fx Reverb
    AU_MAIN_TYPE kAudioUnitType_Effect
    # The standalone app reads the audio input: macOS asks for microphone
    # access with this text, and the hardened runtime needs the entitlement.
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "The standalone app processes the audio coming into your input device."
    HARDENED_RUNTIME_ENABLED TRUE
    HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input
)

juce_generate_juce_header(Kubbe)

# -DSVL_STORE_BUILD=ON: the store (MuseHub) updates the plug-in itself, so no "new version" line; crash reports stay (CONNECT.md).
option(SVL_STORE_BUILD "Build for a store that updates the plug-in itself" OFF)
if(SVL_STORE_BUILD)
    target_compile_definitions(Kubbe PUBLIC SVL_CONNECT_UPDATES=0)
endif()

# The SubverseLab mark and wordmark, cream on transparent, from Assets/Brand/logo,
# and the panel typefaces, so no text depends on a font installed on the machine.
juce_add_binary_data(KubbeAssets SOURCES
    Assets/mark_cream.png Assets/wordmark_cream.png
    Assets/Panel/panel.jpg Assets/Panel/panel_on.jpg   # the hardware, drawn in 3D (tools/panel_assets.py): at rest, and all lamps lit
    Assets/Fonts/texgyreheros-bold.otf Assets/Fonts/texgyreheros-regular.otf
    Assets/Fonts/texgyreheros-italic.otf Assets/Fonts/DejaVuSansMono-Bold.ttf)
set_target_properties(KubbeAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(KUBBE_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_sources(Kubbe PRIVATE ${KUBBE_SOURCES})

set(KUBBE_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 SVL_LICENSING=$<BOOL:${SVL_LICENSING}>)
target_compile_definitions(Kubbe PUBLIC ${KUBBE_DEFS})

target_link_libraries(Kubbe
    PRIVATE
        KubbeAssets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Plugin code built into the console tools below, with the macros the
# plugin wrapper would otherwise define.
set(KUBBE_TOOL_DEFS ${KUBBE_DEFS}
    JucePlugin_Name="KUBBE" JucePlugin_VersionString="${PROJECT_VERSION}"
    SVL_CONNECT_OFFLINE=1   # SvlConnect: the tools never touch the network or the real Connect folder
    JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0
    JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0
    JUCE_MODAL_LOOPS_PERMITTED=1)   # the selftest pumps the message loop for the background licence re-check
set(KUBBE_TOOL_LIBS KubbeAssets
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_audio_formats
    juce::juce_dsp juce::juce_gui_basics juce::juce_graphics juce::juce_core)

# Decay, sync, freeze, determinism and level checks (--selftest), and WAV renders.
juce_add_console_app(render PRODUCT_NAME "render")
juce_generate_juce_header(render)
target_sources(render PRIVATE tests/render.cpp ${KUBBE_SOURCES})
target_compile_definitions(render PRIVATE ${KUBBE_TOOL_DEFS})
target_link_libraries(render PRIVATE ${KUBBE_TOOL_LIBS})

# Draws the editor to a PNG.
juce_add_console_app(ui_snapshot PRODUCT_NAME "ui_snapshot")
juce_generate_juce_header(ui_snapshot)
target_sources(ui_snapshot PRIVATE tests/ui_snapshot.cpp ${KUBBE_SOURCES})
target_compile_definitions(ui_snapshot PRIVATE ${KUBBE_TOOL_DEFS})
target_link_libraries(ui_snapshot PRIVATE ${KUBBE_TOOL_LIBS})

# The films: sound and panel together, frame by frame, moved by a score.
juce_add_console_app(film PRODUCT_NAME "film")
juce_generate_juce_header(film)
target_sources(film PRIVATE tests/film.cpp ${KUBBE_SOURCES})
target_compile_definitions(film PRIVATE ${KUBBE_TOOL_DEFS})
target_link_libraries(film PRIVATE ${KUBBE_TOOL_LIBS})
