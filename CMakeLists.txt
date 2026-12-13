cmake_minimum_required(VERSION 3.22)
project(StemsGenerator VERSION 1.0.0 LANGUAGES C CXX)
add_compile_definitions(SG_VERSION="${PROJECT_VERSION}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(SG_BUILD_APP "Build the JUCE app (standalone)" ON)
set(SG_JUCE_PATH "" CACHE PATH "Optional local JUCE checkout (otherwise fetched from GitHub)")

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---------------------------------------------------------------- engine (pure C++, no JUCE)
add_library(sg_engine STATIC
    Source/engine/Wav.cpp
    Source/engine/Analysis.cpp
    Source/engine/Classifier.cpp
    Source/engine/Zip.cpp
    Source/engine/StemProject.cpp)
target_include_directories(sg_engine PUBLIC Source/engine)
set_target_properties(sg_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(sg_engine PRIVATE /W3 /utf-8 /bigobj)
else()
    target_compile_options(sg_engine PRIVATE -Wall -Wextra)
endif()

add_executable(sg_tests tests/EngineTests.cpp)
target_link_libraries(sg_tests PRIVATE sg_engine)

add_executable(sg_cli tools/sg_cli.cpp)
target_link_libraries(sg_cli PRIVATE sg_engine)

add_executable(sg_make_test_project tools/make_test_project.cpp)
target_link_libraries(sg_make_test_project PRIVATE sg_engine)

enable_testing()
add_test(NAME engine_tests COMMAND sg_tests)

# ---------------------------------------------------------------- app
if(SG_BUILD_APP)
    if(SG_JUCE_PATH)
        add_subdirectory(${SG_JUCE_PATH} JUCE EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.15
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(JUCE)
    endif()

    juce_add_gui_app(StemsGenerator
        COMPANY_NAME "Ephoric"
        COMPANY_WEBSITE "https://www.ephoric.nl"
        BUNDLE_ID "com.ephoric.stemsgenerator"
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
        PRODUCT_NAME "Stems Generator")

    set(SG_APP_SRC
        Source/app/Licensing.cpp
        Source/app/MainComponent.cpp)
    target_sources(StemsGenerator PRIVATE Source/app/Main.cpp ${SG_APP_SRC})

    set(SG_JUCE_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_REPORT_APP_USAGE=0 JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_APPLICATION_NAME_STRING="Stems Generator" JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
    target_compile_definitions(StemsGenerator PRIVATE ${SG_JUCE_DEFS})
    set(SG_JUCE_LIBS juce::juce_gui_extra juce::juce_audio_utils juce::juce_audio_formats juce::juce_cryptography)
    target_link_libraries(StemsGenerator
        PRIVATE sg_engine ${SG_JUCE_LIBS}
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

    # the same window as a VST3 / AU (on the master): drop the export folder in without leaving the DAW
    if(APPLE)
        set(SG_PLUGIN_FORMATS VST3 AU)
    else()
        set(SG_PLUGIN_FORMATS VST3)
    endif()
    juce_add_plugin(StemsGeneratorPlugin
        COMPANY_NAME "Ephoric"
        COMPANY_WEBSITE "https://www.ephoric.nl"
        BUNDLE_ID "com.ephoric.stemsgenerator.plugin"
        PLUGIN_MANUFACTURER_CODE Ephr
        PLUGIN_CODE Sgen
        FORMATS ${SG_PLUGIN_FORMATS}
        PRODUCT_NAME "Stems Generator"
        PLUGIN_NAME "Stems Generator"
        DESCRIPTION "Turns your exported mixer tracks into clean, named stems in one zip"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        VST3_CATEGORIES Fx Tools
        AU_MAIN_TYPE kAudioUnitType_Effect
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(StemsGeneratorPlugin PRIVATE Source/plugin/PluginProcessor.cpp ${SG_APP_SRC})
    target_compile_definitions(StemsGeneratorPlugin PUBLIC ${SG_JUCE_DEFS} JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(StemsGeneratorPlugin
        PRIVATE sg_engine ${SG_JUCE_LIBS} juce::juce_audio_processors
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

    # headless check of the real window: scan, review, export, screenshots
    option(SG_BUILD_APP_CHECK "Build the headless app check" OFF)
    if(SG_BUILD_APP_CHECK)
        juce_add_console_app(sg_app_check PRODUCT_NAME "sg_app_check")
        target_sources(sg_app_check PRIVATE tests/AppCheck.cpp Source/plugin/PluginProcessor.cpp ${SG_APP_SRC})
        target_compile_definitions(sg_app_check PRIVATE ${SG_JUCE_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(sg_app_check PRIVATE sg_engine ${SG_JUCE_LIBS} juce::juce_audio_processors juce::juce_recommended_config_flags)
        if(UNIX AND NOT APPLE)
            target_compile_definitions(sg_app_check PRIVATE JUCE_ALSA=0 JUCE_JACK=0 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0
                JUCE_USE_XCURSOR=0 JUCE_USE_FREETYPE_AMALGAMATED=0)
        endif()
    endif()
endif()
