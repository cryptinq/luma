cmake_minimum_required(VERSION 3.22)
include(cmake/Product.cmake)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
find_program(CCACHE_PROGRAM NAMES ccache sccache)
if(CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}" CACHE STRING "")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}" CACHE STRING "")
endif()

project(Houle VERSION ${HOULE_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(HOULE_TESTS "Build the tests and tools" ON)
option(HOULE_LTO "Link-time optimisation, for packages" OFF)
set(HOULE_SANITIZE "" CACHE STRING "address, undefined, thread, realtime, or a comma-separated list")
if(HOULE_SANITIZE)
    add_compile_options(-fsanitize=${HOULE_SANITIZE} -fno-omit-frame-pointer -g1)
    add_link_options(-fsanitize=${HOULE_SANITIZE})
endif()

add_library(houle_warnings INTERFACE)
if(MSVC)
    target_compile_options(houle_warnings INTERFACE /W4 /wd4100 /wd4244 /wd4267 /wd4305 /wd4324 /utf-8)
    target_compile_definitions(houle_warnings INTERFACE NOMINMAX _USE_MATH_DEFINES)
else()
    target_compile_options(houle_warnings INTERFACE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()

add_subdirectory(external/JUCE EXCLUDE_FROM_ALL)

# --- DSP and engine: plain C++, no JUCE, no user interface.
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h src/engine/*.cpp src/engine/*.h src/params/*.cpp src/params/*.h)
add_library(houle_core STATIC ${CORE_SOURCES})
target_include_directories(houle_core PUBLIC src)
target_include_directories(houle_core SYSTEM PRIVATE external/tuning-library/include)
target_link_libraries(houle_core PRIVATE houle_warnings)
if(NOT MSVC)
    # No -ffast-math: NaN and infinity checks must keep working.
    target_compile_options(houle_core PRIVATE -O3 -fno-math-errno -fno-trapping-math)
else()
    target_compile_options(houle_core PRIVATE $<$<CONFIG:Release,RelWithDebInfo>:/Ob3>) # the small functions of the filters, inlined all the way
endif()

if(MSVC)
    set_source_files_properties(src/core/KernelsAvx2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
elseif(APPLE)
    set_source_files_properties(src/core/KernelsAvx2.cpp PROPERTIES COMPILE_FLAGS "-Xarch_x86_64 -mavx2 -Xarch_x86_64 -mfma") # a string: each -Xarch keeps its argument
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set_source_files_properties(src/core/KernelsAvx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
endif()

# --- Plug-in
juce_add_plugin(Houle
    PRODUCT_NAME "${HOULE_NAME}"
    COMPANY_NAME "${HOULE_COMPANY}"
    BUNDLE_ID "${HOULE_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE ${HOULE_MANUFACTURER_CODE}
    PLUGIN_CODE ${HOULE_PLUGIN_CODE}
    FORMATS VST3 Standalone
    VST3_CATEGORIES Instrument Synth
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    MICROPHONE_PERMISSION_ENABLED FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)
file(GLOB PLUGIN_SOURCES CONFIGURE_DEPENDS src/state/*.cpp src/state/*.h src/plugin/*.cpp src/plugin/*.h src/ui/*.cpp src/ui/*.h)
target_sources(Houle PRIVATE ${PLUGIN_SOURCES})
add_subdirectory(external/MTS-ESP/client EXCLUDE_FROM_ALL)
file(GLOB ASSETS CONFIGURE_DEPENDS assets/fonts/*.ttf tools/factory/wavetables.txt tools/factory/presets.txt tools/factory/levels.txt tools/factory/patterns.txt)
juce_add_binary_data(HouleAssets HEADER_NAME HouleAssets.h NAMESPACE Assets SOURCES ${ASSETS})
target_compile_definitions(Houle PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0 JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1 JUCE_USE_MP3AUDIOFORMAT=1
    HOULE_NAME="${HOULE_NAME}" HOULE_COMPANY="${HOULE_COMPANY}" HOULE_URL="${HOULE_URL}"
    HOULE_PRESET_EXTENSION="${HOULE_PRESET_EXTENSION}" HOULE_VERSION="${HOULE_VERSION}")
target_link_libraries(Houle
    PRIVATE HouleAssets
        juce::juce_audio_basics juce::juce_audio_devices juce::juce_audio_formats
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_core
        juce::juce_data_structures juce::juce_events juce::juce_graphics juce::juce_gui_basics
        juce::juce_gui_extra houle_warnings
    PUBLIC houle_core MtsEspClient juce::juce_recommended_config_flags)
if(HOULE_LTO)
    target_link_libraries(Houle PUBLIC juce::juce_recommended_lto_flags)
endif()
if(HOULE_TESTS)
    add_subdirectory(external/Catch2 EXCLUDE_FROM_ALL)
    function(houle_tool target)
        juce_add_console_app(${target} PRODUCT_NAME ${target})
        target_sources(${target} PRIVATE ${ARGN})
        target_link_libraries(${target} PRIVATE Houle houle_warnings)
        # Uses the shared code without compiling the JUCE modules again.
        target_include_directories(${target} PRIVATE tools/common $<TARGET_PROPERTY:Houle,INCLUDE_DIRECTORIES>)
        target_compile_definitions(${target} PRIVATE
            $<FILTER:$<TARGET_PROPERTY:Houle,COMPILE_DEFINITIONS>,EXCLUDE,JUCE_STANDALONE_APPLICATION>)
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
        foreach(cfg Release Debug RelWithDebInfo)
            string(TOUPPER ${cfg} CFG)
            set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY_${CFG} "${CMAKE_BINARY_DIR}/bin")
        endforeach()
    endfunction()
    houle_tool(houle-render tools/render/Main.cpp)
    houle_tool(houle-shot tools/shot/Main.cpp)
    houle_tool(houle-factory tools/factory/Main.cpp)
    # Another host for the scenarios that Nova cannot play: only JUCE's own VST3 loader, nothing of the synth.
    juce_add_console_app(houle-host PRODUCT_NAME houle-host)
    target_sources(houle-host PRIVATE tools/host/Main.cpp)
    target_include_directories(houle-host PRIVATE tools/common)
    target_link_libraries(houle-host PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
    target_compile_definitions(houle-host PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    set_target_properties(houle-host PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    foreach(cfg RELEASE DEBUG RELWITHDEBINFO)
        set_target_properties(houle-host PROPERTIES RUNTIME_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/bin")
    endforeach()
    file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp tests/*.h)
    houle_tool(houle-tests ${TEST_SOURCES})
    target_link_libraries(houle-tests PRIVATE Catch2::Catch2)
    target_compile_definitions(houle-tests PRIVATE HOULE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
endif()
