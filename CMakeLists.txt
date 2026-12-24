cmake_minimum_required(VERSION 3.22)

# Only Intel Macs are supported. These must be set before project().
set(CMAKE_OSX_ARCHITECTURES "x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.5" CACHE STRING "")

project(B-DRUMPC VERSION 1.3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Pass -DJUCE_SOURCE_DIR=/path/to/JUCE to use a local copy.
set(JUCE_SOURCE_DIR "" CACHE PATH "Local JUCE checkout")
if(JUCE_SOURCE_DIR)
    add_subdirectory(${JUCE_SOURCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a) # 9.0.7
    FetchContent_MakeAvailable(JUCE)
endif()

set(BDRUMPC_SOURCES
    Source/DrumEngine.cpp
    Source/EffectRack.cpp
    Source/Kit.cpp
    Source/PadPanel.cpp
    Source/PluginEditor.cpp
    Source/PluginProcessor.cpp
    Source/SampleAnalysis.cpp
    Source/ColourPanel.cpp
    Source/SampleDisplay.cpp
    Source/SampleEdit.cpp
    Source/TimeStretch.cpp
    Source/Widgets.cpp)

set(BDRUMPC_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST3=1
    BDRUMPC_VERSION="${PROJECT_VERSION}")

set(BDRUMPC_LIBRARIES
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_data_structures
    juce::juce_gui_basics)

juce_add_plugin(BDRUMPC
    PRODUCT_NAME "B-DRUMPC"
    COMPANY_NAME "Boeucc"
    BUNDLE_ID com.boeucc.bdrumpc
    PLUGIN_MANUFACTURER_CODE Boeu
    PLUGIN_CODE Bdpc
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Instrument Drum Sampler)

target_sources(BDRUMPC PRIVATE ${BDRUMPC_SOURCES})
target_compile_definitions(BDRUMPC PUBLIC ${BDRUMPC_DEFINITIONS})
target_link_libraries(BDRUMPC
    PRIVATE ${BDRUMPC_LIBRARIES}
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# An effect that the tests load into the slots.
juce_add_plugin(TestEffect
    PRODUCT_NAME "B-DRUMPC Test Effect"
    COMPANY_NAME "Boeucc"
    BUNDLE_ID com.boeucc.bdrumpc.testeffect
    PLUGIN_MANUFACTURER_CODE Boeu
    PLUGIN_CODE Bdte
    FORMATS VST3
    VST3_CATEGORIES Fx)
target_sources(TestEffect PRIVATE Tests/TestEffect.cpp)
target_compile_definitions(TestEffect PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(TestEffect
    PRIVATE juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

juce_add_console_app(BDRUMPCTests PRODUCT_NAME "BDRUMPCTests")
target_sources(BDRUMPCTests PRIVATE ${BDRUMPC_SOURCES} Tests/Tests.cpp)
target_include_directories(BDRUMPCTests PRIVATE Source)
target_compile_definitions(BDRUMPCTests PRIVATE ${BDRUMPC_DEFINITIONS} JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(BDRUMPCTests
    PRIVATE ${BDRUMPC_LIBRARIES}
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

enable_testing()
add_test(NAME BDRUMPCTests COMMAND BDRUMPCTests)
add_dependencies(BDRUMPCTests BDRUMPC_VST3 TestEffect_VST3)
set_tests_properties(BDRUMPCTests PROPERTIES ENVIRONMENT
    "BDRUMPC_VST3=$<GENEX_EVAL:$<TARGET_PROPERTY:BDRUMPC_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>;BDRUMPC_TEST_EFFECT=$<GENEX_EVAL:$<TARGET_PROPERTY:TestEffect_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
