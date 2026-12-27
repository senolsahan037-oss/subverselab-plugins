cmake_minimum_required(VERSION 3.22)

# SVL milestone 1: the plain C++ engine and its raw render / selftest tool. No JUCE yet (milestone 5 adds the plug-in target).
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "" FORCE)
endif()
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

project(SVL VERSION 2.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# svl: render a preset + note list to a 24-bit WAV, or run --selftest.
add_executable(svl tools/svl.cpp)
target_include_directories(svl PRIVATE Source/engine)
if(MSVC)
    target_compile_options(svl PRIVATE /W4)
    # the selftest builds several 212 KB svl::Engine objects on the stack; Windows gives 1 MB by default (exit 127 with no output before this, CI 26 Dec)
    target_link_options(svl PRIVATE /STACK:16777216)
else()
    target_compile_options(svl PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# ---------------------------------------------------------------- milestone 5: the JING FANG plug-in (Standalone + VST3 + AU)
# Built against JUCE 9.0.1. Offline: -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE (the sahne build keeps a copy).
# Configure with -DSVL_BUILD_PLUGIN=OFF to build only the raw tool.
option(SVL_BUILD_PLUGIN "Build the JING FANG plug-in and its offline checks" ON)
# OFF: the build never writes into ~/Library/Audio/Plug-Ins.
option(SVL_COPY_PLUGINS "Copy the built plug-ins into ~/Library/Audio/Plug-Ins after each build" OFF)
# a look-and-try build for the owner's own screen without the licence gate (this Mac holds no JING FANG sign-in). Never ON for a
# release; turn it OFF and rebuild right after copying the app out (out/dev/).
option(SVL_DEV_UNGATED "DEV ONLY: no licence gate" OFF)

if(SVL_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.1)
    FetchContent_MakeAvailable(JUCE)

    if(APPLE)
        set(JF_FORMATS Standalone VST3 AU)
    else()
        set(JF_FORMATS Standalone VST3)
    endif()
    if(APPLE AND SVL_COPY_PLUGINS)
        set(JF_COPY TRUE)
    else()
        set(JF_COPY FALSE)
    endif()

    juce_add_plugin(JingFang
        COMPANY_NAME "SubverseLab"
        PLUGIN_MANUFACTURER_CODE Svlb
        PLUGIN_CODE Jfsy
        PLUGIN_NAME "JING FANG"
        PRODUCT_NAME "JING FANG"
        BUNDLE_ID com.subverselab.jingfang
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Icon/jingfang_icon_1024.png"    # the dock icon (tools/make_icon.py)
        ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Icon/jingfang_icon_1024.png"
        VERSION "${PROJECT_VERSION}"
        FORMATS ${JF_FORMATS}
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE   # a host keeps its keys; the keyboard asks for focus when it is clicked, the standalone at once
        COPY_PLUGIN_AFTER_BUILD ${JF_COPY}
        VST3_CATEGORIES Instrument Synth
        AU_MAIN_TYPE kAudioUnitType_MusicDevice)
    juce_generate_juce_header(JingFang)
    # JUCE writes Contents/Resources/moduleinfo.json after its ad-hoc signature, which breaks the seal: Live refused the local
    # 1.1.0 copies ("a sealed resource is missing or invalid", 24 Oct). Sign again after the manifest step (local builds only;
    # make_mac_installer.sh signs releases with the Developer ID anyway).
    if(APPLE AND TARGET JingFang_VST3)
        add_custom_command(TARGET JingFang_VST3 POST_BUILD
            COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:JingFang_VST3>"
            COMMENT "re-sign JING FANG.vst3 after moduleinfo.json")
    endif()

    # Panel typefaces and the SubverseLab marks, compiled in.
    juce_add_binary_data(JingFangAssets HEADER_NAME BinaryData.h NAMESPACE BinaryData SOURCES
        Assets/mark_cream.png
        Assets/Fonts/texgyreheros-bold.otf Assets/Fonts/texgyreheros-regular.otf Assets/Fonts/DejaVuSansMono-Bold.ttf
        Assets/Panel/panel_v5_2x.png Assets/Panel/layout_v5.json Assets/Panel/knob_green.png Assets/Panel/bender.pack Assets/Panel/dragon_overlay.png
        Assets/Panel/doors.json
        Assets/Panel/seq/switch_up.png Assets/Panel/seq/switch_mid.png Assets/Panel/seq/switch_down.png
        Assets/Panel/seq/led_off.png Assets/Panel/seq/led_on.png Assets/Panel/seq/chicken.png
        Assets/Panel/seq/jack.png Assets/Panel/seq/step_off.png Assets/Panel/seq/step_on.png Assets/Panel/seq/step_acc.png)
    set_target_properties(JingFangAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)
    # Factory presets: the same XML files `svl render` reads (presets/<family>/*.xml), compiled in.
    file(GLOB_RECURSE JF_PRESET_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/presets/*.xml")
    juce_add_binary_data(JingFangPresets HEADER_NAME FactoryPresets.h NAMESPACE FactoryPresets SOURCES ${JF_PRESET_FILES})
    set_target_properties(JingFangPresets PROPERTIES POSITION_INDEPENDENT_CODE ON)

    set(JF_SOURCES Source/plugin/PluginProcessor.cpp Source/plugin/PluginEditor.cpp Source/plugin/PanelFace.cpp Source/plugin/Ui.cpp Source/plugin/Keyboard.cpp
        Source/plugin/Dragon.cpp Source/plugin/PatchBay.cpp Source/plugin/Scopes.cpp Source/plugin/AnalogDoor.cpp Source/plugin/Analog.cpp Source/plugin/MidiClip.cpp Source/plugin/PluginGenerate.cpp Source/plugin/GenPanel.cpp
    Source/plugin/LabDoor.cpp Source/plugin/FxDoor.cpp Source/plugin/Camera.cpp Source/plugin/SignIn.cpp Source/Licensing/Rights.cpp
    Source/plugin/Recorder.cpp Source/plugin/HoverLine.cpp
    # SCORE: the notes as a staff, MusicXML and a MIDI clip (since 2.0)
    Source/engine/score/SvlScore.cpp Source/plugin/score/ScoreSheet.cpp Source/plugin/score/ScoreRoom.cpp)
    set(JF_INCLUDES Source/engine Source/engine/score Source/plugin Source/plugin/score)
    # the camera's recorder: the platform video encoder (H.264 + AAC .mp4)
    if(APPLE)
        enable_language(OBJCXX)
        list(APPEND JF_SOURCES Source/plugin/VideoWriter_mac.mm)
        set_source_files_properties(Source/plugin/VideoWriter_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        set(JF_VIDEO_LIBS "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo")
    elseif(WIN32)
        list(APPEND JF_SOURCES Source/plugin/VideoWriter_win.cpp)
        # mfplat / mfreadwrite are delay-loaded: without Media Foundation (Windows N editions, Windows Server, the CI runner) the plug-in
        # still loads and only REC says so (VideoWriter_win.cpp checks with LoadLibrary first). 26 Dec 2026, CI exit 127.
        set(JF_VIDEO_LIBS mfplat mfreadwrite mfuuid delayimp)
        set(JF_VIDEO_LINKOPTS "/DELAYLOAD:mfplat.dll" "/DELAYLOAD:mfreadwrite.dll")
    endif()
    # the desktop app opens its sound card itself (SoundCard.h); its window is JUCE's own
    target_sources(JingFang PRIVATE ${JF_SOURCES} Source/plugin/StandaloneApp.cpp)
    target_compile_definitions(JingFang PUBLIC JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
    target_include_directories(JingFang PRIVATE ${JF_INCLUDES})
    set(JF_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_compile_definitions(JingFang PUBLIC ${JF_DEFS})
    if(SVL_DEV_UNGATED)
        message(WARNING "SVL_DEV_UNGATED is ON: this JING FANG has no licence gate (for the owner's screen only, never release it)")
        target_compile_definitions(JingFang PUBLIC JF_DEV_UNGATED=1)
    endif()
    target_link_libraries(JingFang
        PRIVATE JingFangAssets JingFangPresets juce::juce_audio_utils juce::juce_cryptography   # cryptography: the signed grants (Licensing/Grant.h)
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
    target_link_libraries(JingFang PRIVATE ${JF_VIDEO_LIBS})
    if(JF_VIDEO_LINKOPTS)
        target_link_options(JingFang PUBLIC ${JF_VIDEO_LINKOPTS})
    endif()
    if(APPLE)
        target_link_libraries(JingFang PRIVATE "-framework Carbon")   # HIToolbox: the keyboard layout (Keyboard.cpp)
    endif()

    # Offline checks built against the same sources (no host, no screen).
    set(JF_TOOL_DEFS ${JF_DEFS} JucePlugin_Name="JING FANG" JucePlugin_VersionString="${PROJECT_VERSION}"
        JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0
        # the licence gate's test hooks (Source/Licensing/Rights.h): the tools are always owned unless a check hands in its own
        # Rights with the fixture's throwaway key. Never on the plug-in target: there only the production key and a signed grant unlock.
        JF_RIGHTS_TESTS=1
        # SvlConnect (CONNECT.md): the check tools never touch the network or the real Connect folder
        SVL_CONNECT_OFFLINE=1)
    function(jf_tool name)
        juce_add_console_app(${name} PRODUCT_NAME "${name}")
        juce_generate_juce_header(${name})
        target_sources(${name} PRIVATE tests/${name}.cpp ${JF_SOURCES})
        target_include_directories(${name} PRIVATE ${JF_INCLUDES})
        target_compile_definitions(${name} PRIVATE ${JF_TOOL_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(${name} PRIVATE JingFangAssets JingFangPresets
            juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_basics juce::juce_cryptography juce::juce_recommended_config_flags
            ${JF_VIDEO_LIBS})
        if(JF_VIDEO_LINKOPTS)
            target_link_options(${name} PRIVATE ${JF_VIDEO_LINKOPTS})
        endif()
        if(MSVC)   # the checks build whole JingFangProcessor objects (353 KB) on the stack; Windows gives 1 MB (ui_snapshot 0xC00000FD, CI 26 Dec).
                   # MSVC gives main() one frame for every block: plugin_check's 62 processors are 21.9 MB (0xC00000FD at 16 MB, CI 27 Dec)
            target_link_options(${name} PRIVATE /STACK:67108864)
        endif()
        if(APPLE)
            target_link_libraries(${name} PRIVATE "-framework Carbon")
        endif()
    endfunction()
    # plugin_check: the processor against the raw engine path (`svl render`), state, presets, keyswitch write-back.
    jf_tool(plugin_check)
    # ui_snapshot: draws the panel to PNGs without a screen and runs the panel checks (glide, double-click, help, lockup, keyboard).
    jf_tool(ui_snapshot)
    # rec_check: the camera's REC end to end in real time (a 4 s .mp4 for ffprobe)
    jf_tool(rec_check)
    # bend_check: the pitch bend lands a held note on the next key of the tuning (engine, strip, MIDI wheel, panel rows)
    jf_tool(bend_check)
    # demo_render: the ads, rendered from the plug-in itself (frames + audio, no screen capture)
    jf_tool(demo_render)
    # preset_storm: bug 1 of 20 Oct (fast preset / set / slot switching while the host plays left the channel silent)
    jf_tool(preset_storm)
    # score_check: the SCORE layer (KALEM score port: Source/engine/score, Source/plugin/score): KALEM parity, makam phrases, MusicXML, MIDI, the room + snapshots
    jf_tool(score_check)

    # FARABI left this project on 19 Dec 2026 (owner 13 Dec: the engines go their own ways): 01_Products/subverselab-farabi
    # midi_play (GENERATE plan §7): a .mid through the processor, to measure how a dragged-out clip sounds when it comes back
    jf_tool(midi_play)
    # rack_capture / rack_render (work order 1.x item 6 preparation): host Reason Rack Plugin as a local measurement reference
    set(JF_RACK_DEFS JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_APPLICATION_NAME_STRING="rack" JUCE_APPLICATION_VERSION_STRING="1.0.0")
    foreach(name rack_capture rack_render)
        if(name STREQUAL rack_capture)
            juce_add_gui_app(${name} PRODUCT_NAME "${name}")
        else()
            juce_add_console_app(${name} PRODUCT_NAME "${name}")
        endif()
        juce_generate_juce_header(${name})
        target_sources(${name} PRIVATE tests/${name}.cpp)
        target_compile_definitions(${name} PRIVATE ${JF_RACK_DEFS})
        target_link_libraries(${name} PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics
            juce::juce_recommended_config_flags)
    endforeach()
endif()
