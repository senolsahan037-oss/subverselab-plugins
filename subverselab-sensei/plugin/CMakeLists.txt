cmake_minimum_required(VERSION 3.22)

# SENSEI plug-in shell (P1b). Everything builds into plugin/build; nothing is copied into ~/Library/Audio/Plug-Ins.
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "" FORCE)
endif()
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

project(SENSEI VERSION 0.9.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(SVL_COPY_PLUGINS "Copy the built plug-ins into ~/Library/Audio/Plug-Ins after each build" OFF)

# JUCE 9.0.1, the family's version. Offline: an existing checkout (the studio project's) is used when no path is given.
set(SVL_JUCE_LOCAL "${CMAKE_CURRENT_SOURCE_DIR}/../../subverselab-studio/build/_deps/juce-src")
if(NOT FETCHCONTENT_SOURCE_DIR_JUCE AND EXISTS "${SVL_JUCE_LOCAL}/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_JUCE "${SVL_JUCE_LOCAL}" CACHE PATH "" FORCE)
endif()
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.1)
FetchContent_MakeAvailable(JUCE)

# The C++ engine (P1a), bit-exact with the JS engine. Only the library is built.
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../engine/cpp ${CMAKE_BINARY_DIR}/engine EXCLUDE_FROM_ALL)

juce_add_binary_data(SenseiAssets SOURCES
    Assets/mark_cream.png Assets/mark_ink.png Assets/Fonts/texgyreheros-bold.otf Assets/Fonts/texgyreheros-regular.otf Assets/Fonts/DejaVuSansMono-Bold.ttf)
set_target_properties(SenseiAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(SENSEI_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/SenseiCore.cpp Source/Export.cpp)
set(SENSEI_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
# The sound bank (P1c-1): sensei_bank.txt + every sound file the pools and kits use (engine/cpp/sound/bank/files.txt, from proto2/sounds) goes into each bundle's
# Contents/Resources/Bank (a zip for Windows, D42). Regenerate with `node engine/cpp/sound/tools/write_sound_golden.mjs` (writes the bank and the golden).
set(SENSEI_BANK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../engine/cpp/sound/bank")
set(SENSEI_SOUND_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../proto2/sounds")

if(APPLE AND SVL_COPY_PLUGINS)
    set(SENSEI_COPY TRUE)
else()
    set(SENSEI_COPY FALSE)
endif()

function(sensei_target tgt)
    target_sources(${tgt} PRIVATE ${SENSEI_SOURCES})
    target_compile_definitions(${tgt} PUBLIC ${SENSEI_DEFS})
    target_include_directories(${tgt} PRIVATE Source)
    target_link_libraries(${tgt}
        PRIVATE SenseiAssets sensei_engine sensei_sound juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endfunction()

# 1) The instrument: plays its own sounds and sends MIDI to the host. VST3, AU (aumu) and Standalone.
if(APPLE)
    set(SENSEI_FORMATS Standalone VST3 AU)
else()
    set(SENSEI_FORMATS Standalone VST3)
endif()
juce_add_plugin(SENSEI
    COMPANY_NAME "SubverseLab"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon_1024.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon_256.png"
    PLUGIN_MANUFACTURER_CODE Svlb
    PLUGIN_CODE Sens
    PLUGIN_NAME "SENSEI"
    PRODUCT_NAME "SENSEI"
    BUNDLE_ID com.subverselab.sensei
    VERSION "0.9.0"
    FORMATS ${SENSEI_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${SENSEI_COPY}
    VST3_CATEGORIES Instrument Drum
    AU_MAIN_TYPE kAudioUnitType_MusicDevice)
juce_generate_juce_header(SENSEI)
sensei_target(SENSEI)

# 2) The AU MIDI effect for Logic (aumi): same sources, no audio buses, MIDI only. AU only.
if(APPLE)
    juce_add_plugin(SENSEIMidi
        COMPANY_NAME "SubverseLab"
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon_1024.png"
        ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon_256.png"
        PLUGIN_MANUFACTURER_CODE Svlb
        PLUGIN_CODE Snsm
        PLUGIN_NAME "SENSEI MIDI"
        PRODUCT_NAME "SENSEI MIDI"
        BUNDLE_ID com.subverselab.sensei.midi
        VERSION "0.9.0"
        FORMATS AU
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT TRUE
        IS_MIDI_EFFECT TRUE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD ${SENSEI_COPY}
        AU_MAIN_TYPE kAudioUnitType_MIDIProcessor)
    juce_generate_juce_header(SENSEIMidi)
    sensei_target(SENSEIMidi)
endif()

# The sound bank goes into every instrument bundle (the MIDI effect makes no sound). Only files that changed are copied again.
foreach(t SENSEI_Standalone SENSEI_VST3 SENSEI_AU)
    if(TARGET ${t})
        if(APPLE)
            add_custom_command(TARGET ${t} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -DBANK_DIR=${SENSEI_BANK_DIR} -DSOUND_SRC=${SENSEI_SOUND_SRC} -DDST=$<TARGET_BUNDLE_DIR:${t}>/Contents/Resources/Bank
                        -P ${CMAKE_CURRENT_SOURCE_DIR}/copy_bank.cmake VERBATIM)
        endif()
    endif()
endforeach()

# Mac only: it reads the dev bank and the bundle bank by path (TARGET_BUNDLE_DIR is a bundle-only expression; Windows CI builds the VST3 alone).
if(APPLE)
# sensei_check: the processor offline against the raw engine (MIDI timing, audio level, state, CPU). --selftest runs everything.
juce_add_console_app(sensei_check PRODUCT_NAME "sensei_check")
juce_generate_juce_header(sensei_check)
target_sources(sensei_check PRIVATE tests/sensei_check.cpp ${SENSEI_SOURCES})
target_compile_definitions(sensei_check PRIVATE ${SENSEI_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1 SVL_CONNECT_OFFLINE=1
    JucePlugin_Name="SENSEI" JucePlugin_VersionString="${PROJECT_VERSION}"
    JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=1 JucePlugin_IsMidiEffect=0
    SENSEI_DEV_BANK_FILE="${SENSEI_BANK_DIR}/sensei_bank.txt" SENSEI_DEV_SOUND_ROOT="${SENSEI_SOUND_SRC}"
    SENSEI_BANK_FILES_TXT="${SENSEI_BANK_DIR}/files.txt" SENSEI_SOUND_GOLDEN="${CMAKE_CURRENT_SOURCE_DIR}/../engine/cpp/sound/golden/sound_golden.txt"
    SENSEI_BUNDLE_BANK_DIR="$<TARGET_BUNDLE_DIR:SENSEI_VST3>/Contents/Resources/Bank")
add_dependencies(sensei_check SENSEI_VST3)
target_include_directories(sensei_check PRIVATE Source)
target_link_libraries(sensei_check PRIVATE SenseiAssets sensei_engine sensei_sound
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics juce::juce_graphics juce::juce_core
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
