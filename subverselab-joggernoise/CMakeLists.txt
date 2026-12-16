cmake_minimum_required(VERSION 3.22)

if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "" FORCE)
endif()
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

project(JoggerNoise VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Build:  cmake -S . -B build -DFETCHCONTENT_SOURCE_DIR_JUCE=/Users/senolsahan/Developer/JUCE-9.0.1 && cmake --build build -j
option(SVL_COPY_PLUGINS "Copy built plug-ins into ~/Library/Audio/Plug-Ins after each build" OFF)

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.1)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(JN_FORMATS VST3 AU)
else()
    set(JN_FORMATS VST3)
endif()
if(APPLE AND SVL_COPY_PLUGINS)
    set(JN_COPY TRUE)
else()
    set(JN_COPY FALSE)
endif()

juce_add_plugin(JoggerNoise
    COMPANY_NAME "SubverseLab"
    PLUGIN_MANUFACTURER_CODE Svlb
    PLUGIN_CODE Jogn
    PLUGIN_NAME "JOGGERNOISE"
    PRODUCT_NAME "JOGGERNOISE"
    BUNDLE_ID com.subverselab.joggernoise
    VERSION "1.0.0"
    FORMATS ${JN_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD ${JN_COPY}
    VST3_CATEGORIES Fx Distortion
    AU_MAIN_TYPE kAudioUnitType_Effect)

juce_generate_juce_header(JoggerNoise)

juce_add_binary_data(JoggerAssets SOURCES
    Assets/Images/mark_cream.png
    Assets/Fonts/texgyreheros-bold.otf Assets/Fonts/texgyreheros-regular.otf Assets/Fonts/DejaVuSansMono-Bold.ttf
    Assets/Fonts/Oswald-Bold.ttf)
set_target_properties(JoggerAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(JN_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_sources(JoggerNoise PRIVATE ${JN_SOURCES})
set(JN_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_compile_definitions(JoggerNoise PUBLIC ${JN_DEFS})
target_link_libraries(JoggerNoise
    PRIVATE JoggerAssets juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Headless snapshot of the editor, the signature checks (--check) and the sound checks (--selftest).
juce_add_console_app(ui_snapshot PRODUCT_NAME "ui_snapshot")
juce_generate_juce_header(ui_snapshot)
target_sources(ui_snapshot PRIVATE tests/ui_snapshot.cpp ${JN_SOURCES})
target_compile_definitions(ui_snapshot PRIVATE ${JN_DEFS}
    JucePlugin_Name="JOGGERNOISE" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0
    JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0 JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_VersionString="${PROJECT_VERSION}" SVL_CONNECT_OFFLINE=1)
target_link_libraries(ui_snapshot PRIVATE JoggerAssets
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics juce::juce_graphics juce::juce_core
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
