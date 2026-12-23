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

project(Luma VERSION ${LUMA_VERSION} LANGUAGES C CXX)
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

option(LUMA_TESTS "Build the tests and tools" ON)
option(LUMA_LTO "Link-time optimisation, for packages" OFF)
set(LUMA_SANITIZE "" CACHE STRING "address, undefined, thread, realtime, or a comma-separated list")
if(LUMA_SANITIZE)
    add_compile_options(-fsanitize=${LUMA_SANITIZE} -fno-omit-frame-pointer -g1)
    add_link_options(-fsanitize=${LUMA_SANITIZE})
endif()

add_library(luma_warnings INTERFACE)
if(MSVC)
    target_compile_options(luma_warnings INTERFACE /W4 /wd4100 /wd4244 /wd4267 /wd4305 /wd4324 /utf-8)
    target_compile_definitions(luma_warnings INTERFACE NOMINMAX _USE_MATH_DEFINES)
else()
    target_compile_options(luma_warnings INTERFACE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()

add_subdirectory(external/JUCE EXCLUDE_FROM_ALL)

# --- DSP and engine: plain C++, no JUCE, no user interface.
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h src/engine/*.cpp src/engine/*.h src/params/*.cpp src/params/*.h)
add_library(luma_core STATIC ${CORE_SOURCES})
target_include_directories(luma_core PUBLIC src)
target_include_directories(luma_core SYSTEM PRIVATE external/tuning-library/include)
target_link_libraries(luma_core PRIVATE luma_warnings)
if(NOT MSVC)
    # No -ffast-math: NaN and infinity checks must keep working.
    # Nor contraction of a * b + c: a sound is the same on every processor.
    target_compile_options(luma_core PRIVATE -O3 -fno-math-errno -fno-trapping-math -ffp-contract=off)
else()
    # The engine alone is given to the Clang that comes with Visual Studio, when it is installed: about 30 % less time
    # for the filters. The rest, the tests and their yardstick included, stays with the compiler of the project.
    if(CMAKE_GENERATOR MATCHES "Visual Studio" AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND NOT CMAKE_GENERATOR_TOOLSET
       AND EXISTS "${CMAKE_GENERATOR_INSTANCE}/VC/Tools/Llvm/x64/bin/clang-cl.exe")
        message(STATUS "Engine: compiled by the Clang of Visual Studio")
        set_target_properties(luma_core PROPERTIES VS_PLATFORM_TOOLSET ClangCL)
        target_compile_options(luma_core PRIVATE /clang:-O3 /clang:-fno-math-errno /clang:-ffp-contract=off)
    else()
        message(STATUS "Engine: compiled by ${CMAKE_CXX_COMPILER_ID}")
        target_compile_options(luma_core PRIVATE $<$<CONFIG:Release,RelWithDebInfo>:/Ob3>) # the small functions of the filters, inlined all the way
    endif()
endif()

if(MSVC)
    set_source_files_properties(src/core/KernelsAvx2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
elseif(APPLE)
    set_source_files_properties(src/core/KernelsAvx2.cpp PROPERTIES COMPILE_FLAGS "-Xarch_x86_64 -mavx2 -Xarch_x86_64 -mfma") # a string: each -Xarch keeps its argument
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set_source_files_properties(src/core/KernelsAvx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
endif()

# --- Plug-in
juce_add_plugin(Luma
    PRODUCT_NAME "${LUMA_NAME}"
    COMPANY_NAME "${LUMA_COMPANY}"
    BUNDLE_ID "${LUMA_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE ${LUMA_MANUFACTURER_CODE}
    PLUGIN_CODE ${LUMA_PLUGIN_CODE}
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
target_sources(Luma PRIVATE ${PLUGIN_SOURCES})
add_subdirectory(external/MTS-ESP/client EXCLUDE_FROM_ALL)
file(GLOB ASSETS CONFIGURE_DEPENDS assets/fonts/*.ttf tools/factory/wavetables.txt tools/factory/presets.txt tools/factory/levels.txt tools/factory/patterns.txt)
juce_add_binary_data(LumaAssets HEADER_NAME LumaAssets.h NAMESPACE Assets SOURCES ${ASSETS})
target_compile_definitions(Luma PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0 JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1 JUCE_USE_MP3AUDIOFORMAT=1
    LUMA_NAME="${LUMA_NAME}" LUMA_COMPANY="${LUMA_COMPANY}" LUMA_URL="${LUMA_URL}"
    LUMA_PRESET_EXTENSION="${LUMA_PRESET_EXTENSION}" LUMA_VERSION="${LUMA_VERSION}")
target_link_libraries(Luma
    PRIVATE LumaAssets
        juce::juce_audio_basics juce::juce_audio_devices juce::juce_audio_formats
        juce::juce_audio_processors juce::juce_audio_utils juce::juce_core
        juce::juce_data_structures juce::juce_events juce::juce_graphics juce::juce_gui_basics
        juce::juce_gui_extra luma_warnings
    PUBLIC luma_core MtsEspClient juce::juce_recommended_config_flags)
if(NOT MSVC)
    # As in the core: what is computed here (the recordings and tables of the factory) is the same on every processor.
    target_compile_options(Luma PRIVATE -ffp-contract=off)
    # The FLAC decoder computes with whatever a damaged file holds: the overflow of its integers is defined, not left to the compiler.
    # Defined, it is no fault any more, but the sanitizer still reports it: it is told so, for these two files of JUCE only. All the rest is still checked.
    set_source_files_properties(external/JUCE/modules/juce_audio_formats/juce_audio_formats_flac_1.c external/JUCE/modules/juce_audio_formats/juce_audio_formats_flac_2.c
        PROPERTIES COMPILE_OPTIONS "-fwrapv;-fno-sanitize=signed-integer-overflow")
endif()
if(LUMA_LTO)
    target_link_libraries(Luma PUBLIC juce::juce_recommended_lto_flags)
endif()
if(LUMA_TESTS)
    add_subdirectory(external/Catch2 EXCLUDE_FROM_ALL)
    function(luma_tool target)
        juce_add_console_app(${target} PRODUCT_NAME ${target})
        target_sources(${target} PRIVATE ${ARGN})
        target_link_libraries(${target} PRIVATE Luma luma_warnings)
        # Uses the shared code without compiling the JUCE modules again.
        target_include_directories(${target} PRIVATE tools/common $<TARGET_PROPERTY:Luma,INCLUDE_DIRECTORIES>)
        target_compile_definitions(${target} PRIVATE
            $<FILTER:$<TARGET_PROPERTY:Luma,COMPILE_DEFINITIONS>,EXCLUDE,JUCE_STANDALONE_APPLICATION>)
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
        foreach(cfg Release Debug RelWithDebInfo)
            string(TOUPPER ${cfg} CFG)
            set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY_${CFG} "${CMAKE_BINARY_DIR}/bin")
        endforeach()
    endfunction()
    luma_tool(luma-render tools/render/Main.cpp)
    luma_tool(luma-shot tools/shot/Main.cpp)
    luma_tool(luma-factory tools/factory/Main.cpp)
    # Another host for the scenarios that Nova cannot play: only JUCE's own VST3 loader, nothing of the synth.
    juce_add_console_app(luma-host PRODUCT_NAME luma-host)
    target_sources(luma-host PRIVATE tools/host/Main.cpp)
    target_include_directories(luma-host PRIVATE tools/common)
    target_link_libraries(luma-host PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
    target_compile_definitions(luma-host PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    set_target_properties(luma-host PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    foreach(cfg RELEASE DEBUG RELWITHDEBINFO)
        set_target_properties(luma-host PROPERTIES RUNTIME_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/bin")
    endforeach()
    file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp tests/*.h)
    luma_tool(luma-tests ${TEST_SOURCES})
    target_link_libraries(luma-tests PRIVATE Catch2::Catch2)
    if(MSVC)
        target_link_options(luma-tests PRIVATE /STACK:8388608) # as elsewhere: the tests keep whole engines there, the plug-in does not
    endif()
    target_compile_definitions(luma-tests PRIVATE LUMA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
endif()
