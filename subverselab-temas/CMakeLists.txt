cmake_minimum_required(VERSION 3.22)

# Release builds run natively on Apple Silicon and Intel Macs (a quick local build may pass -DCMAKE_OSX_ARCHITECTURES=arm64).
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

project(Temas VERSION 0.9.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE is fetched by CMake. To build offline against a checkout already on disk, pass
# -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE (this Mac: ~/Developer/JUCE-9.0.1).
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.1)
FetchContent_MakeAvailable(JUCE)

# -DSVL_COPY_PLUGINS=ON installs the built plug-ins into ~/Library/Audio/Plug-Ins (macOS). Off by default.
option(SVL_COPY_PLUGINS "Copy the built plug-ins into the user plug-in folders after the build (macOS)" OFF)

if(APPLE)
    set(TEMAS_FORMATS Standalone VST3 AU)
    set(TEMAS_COPY_AFTER_BUILD ${SVL_COPY_PLUGINS})
else()
    set(TEMAS_FORMATS Standalone VST3)
    set(TEMAS_COPY_AFTER_BUILD FALSE)
endif()

juce_add_plugin(Temas
    COMPANY_NAME "SubverseLab"
    PLUGIN_MANUFACTURER_CODE Svlb
    PLUGIN_CODE Tmas
    PLUGIN_NAME "TEMAS"
    PRODUCT_NAME "TEMAS"
    BUNDLE_ID com.subverselab.temas
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/AppIcon/AppIcon_1024.png"        # the family standard: make_app_icon.py --name TEMAS
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/AppIcon/AppIcon_1024.png"
    VERSION "${PROJECT_VERSION}"
    FORMATS ${TEMAS_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD ${TEMAS_COPY_AFTER_BUILD}
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    HARDENED_RUNTIME_ENABLED TRUE
)

juce_generate_juce_header(Temas)

# Dock icon as an asset catalog (macOS 26 and later draw a plain .icns on a grey plate).
include(${CMAKE_CURRENT_SOURCE_DIR}/../subverselab-plugin-common/cmake/SvlAppIcon.cmake)
svl_app_icon(Temas "${CMAKE_CURRENT_SOURCE_DIR}/Assets/AppIcon")

# The SubverseLab mark (cream, from Assets/Brand/logo) and the panel typefaces, so no text depends on an installed font.
juce_add_binary_data(TemasAssets SOURCES
    Assets/mark_cream.png
    Assets/panel_base.jpg Assets/panel_brows.jpg Assets/panel_eyes.jpg Assets/panel_keys.jpg Assets/panel_parts.png
    Assets/Fonts/texgyreheros-bold.otf Assets/Fonts/texgyreheros-regular.otf Assets/Fonts/DejaVuSansMono-Bold.ttf)
set_target_properties(TemasAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(TEMAS_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp)
# The desktop app opens the sound card itself (SoundCard.h): JUCE would take its smallest block, 16 samples, and the sound tears.
target_sources(Temas PRIVATE ${TEMAS_SOURCES} Source/StandaloneApp.cpp)
target_compile_definitions(Temas PUBLIC JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)

# Each changed part of the panel is painted by itself. Without it macOS joins them into one rectangle, and a note in the contact strip
# repaints the face, HAVOC and all that lies between them 30 times a second.
set(TEMAS_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1)
target_compile_definitions(Temas PUBLIC ${TEMAS_DEFS})

target_link_libraries(Temas
    PRIVATE
        TemasAssets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Plugin code built into the console tools below, with the macros the plugin wrapper would otherwise define.
set(TEMAS_TOOL_DEFS ${TEMAS_DEFS}
    JucePlugin_Name="TEMAS" JucePlugin_VersionString="${PROJECT_VERSION}"
    SVL_CONNECT_OFFLINE=1   # SvlConnect: the tools never touch the network or the real data folder
    JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1
    JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
set(TEMAS_TOOL_LIBS TemasAssets
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_audio_formats
    juce::juce_dsp juce::juce_gui_basics juce::juce_graphics juce::juce_core)

# The checks (--selftest) and WAV renders.
juce_add_console_app(render PRODUCT_NAME "render")
juce_generate_juce_header(render)
target_sources(render PRIVATE tests/render.cpp ${TEMAS_SOURCES})
target_compile_definitions(render PRIVATE ${TEMAS_TOOL_DEFS})
target_link_libraries(render PRIVATE ${TEMAS_TOOL_LIBS} juce::juce_recommended_config_flags)

# Draws the editor to a PNG and checks the panel's signature.
juce_add_console_app(ui_snapshot PRODUCT_NAME "ui_snapshot")
juce_generate_juce_header(ui_snapshot)
target_sources(ui_snapshot PRIVATE tests/ui_snapshot.cpp ${TEMAS_SOURCES})
target_compile_definitions(ui_snapshot PRIVATE ${TEMAS_TOOL_DEFS})
target_link_libraries(ui_snapshot PRIVATE ${TEMAS_TOOL_LIBS} juce::juce_recommended_config_flags)
