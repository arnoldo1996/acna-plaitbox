cmake_minimum_required(VERSION 3.22)

project(AcnaPlaitbox
        VERSION 0.1.0
        DESCRIPTION "ACNA PLAITBOX - autonomous generative music workstation"
        LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Global configuration
# ---------------------------------------------------------------------------

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(ACNA_BUILD_TOOLS "Build offline DSP tools (renderers, benchmarks)" ON)
option(ACNA_BUILD_TESTS "Build the test suite" ON)

add_library(acna_build_flags INTERFACE)
target_compile_definitions(acna_build_flags INTERFACE
  _USE_MATH_DEFINES
  NOMINMAX)
if(MSVC)
  target_compile_options(acna_build_flags INTERFACE /W4 /permissive- /Zc:__cplusplus)
  # MSVC reports the QT front end is not used; keep the console quiet.
  target_compile_options(acna_build_flags INTERFACE /utf-8)
else()
  target_compile_options(acna_build_flags INTERFACE -Wall -Wextra -Wno-unused-parameter)
endif()

# ---------------------------------------------------------------------------
# Vendored Mutable Instruments Plaits DSP (+ stmlib)
#
# Only the portable DSP sources are compiled. The STM32 firmware, drivers and
# hardware assets are deliberately excluded. See THIRD_PARTY_NOTICES.md for
# provenance and the list of local modifications.
# ---------------------------------------------------------------------------

set(ACNA_EURORACK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/eurorack")

if(NOT EXISTS "${ACNA_EURORACK_DIR}/plaits/dsp/voice.cc")
  message(FATAL_ERROR
    "Plaits DSP sources not found at ${ACNA_EURORACK_DIR}.\n"
    "Run: git clone --depth 1 --filter=blob:none --sparse https://github.com/pichenettes/eurorack.git third_party/eurorack\n"
    "     git -C third_party/eurorack sparse-checkout set plaits/dsp plaits/resources plaits/resources.cc plaits/resources.h plaits/user_data.h stmlib")
endif()

file(GLOB_RECURSE PLAITS_DSP_SOURCES CONFIGURE_DEPENDS
  "${ACNA_EURORACK_DIR}/plaits/dsp/*.cc")

add_library(acna_plaits_dsp STATIC
  ${PLAITS_DSP_SOURCES}
  "${ACNA_EURORACK_DIR}/plaits/resources.cc"
  "${ACNA_EURORACK_DIR}/stmlib/dsp/units.cc"
  "${ACNA_EURORACK_DIR}/stmlib/utils/random.cc")

set_target_properties(acna_plaits_dsp PROPERTIES
  POSITION_INDEPENDENT_CODE ON
  FOLDER "ThirdParty")

# The upstream DSP is written for a bare-metal target. TEST disables the
# linker-section attributes and swaps the flash-backed user data accessor for
# a portable stub (see plaits/user_data.h).
target_compile_definitions(acna_plaits_dsp PUBLIC TEST _USE_MATH_DEFINES NOMINMAX)
target_include_directories(acna_plaits_dsp PUBLIC "${ACNA_EURORACK_DIR}")

if(MSVC)
  target_compile_options(acna_plaits_dsp PRIVATE /W0 /wd4244 /wd4305)
else()
  target_compile_options(acna_plaits_dsp PRIVATE -w)
endif()

# ---------------------------------------------------------------------------
# ACNA core: synthesis wrapper, voice management, shared utilities.
# Deliberately free of any UI, plugin or device framework dependency so that it
# can be unit tested headlessly and reused by the VST3 and standalone targets.
# ---------------------------------------------------------------------------

add_library(acna_core STATIC
  Source/Core/ModelCatalog.cpp
  Source/Core/WavWriter.cpp
  Source/DSP/PlaitsAdapter.cpp
  Source/DSP/VoiceInstance.cpp
  Source/DSP/VoiceManager.cpp)

target_include_directories(acna_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_link_libraries(acna_core PUBLIC acna_plaits_dsp acna_build_flags)

# ---------------------------------------------------------------------------
# Tools and tests
# ---------------------------------------------------------------------------

if(ACNA_BUILD_TOOLS)
  add_executable(acna_render_models Tools/render_models/main.cpp)
  target_link_libraries(acna_render_models PRIVATE acna_core)

  add_executable(acna_bench Tools/bench/main.cpp)
  target_link_libraries(acna_bench PRIVATE acna_core)

  add_executable(acna_demo Tools/demo/main.cpp)
  target_link_libraries(acna_demo PRIVATE acna_core)

  add_executable(acna_soak Tools/soak/main.cpp)
  target_link_libraries(acna_soak PRIVATE acna_core)
  if(WIN32)
    target_link_libraries(acna_soak PRIVATE psapi)
  endif()
endif()

if(ACNA_BUILD_TESTS)
  enable_testing()
  add_executable(acna_dsp_tests Tests/dsp_tests.cpp)
  target_link_libraries(acna_dsp_tests PRIVATE acna_core)
  add_test(NAME dsp_tests COMMAND acna_dsp_tests)

  if(TARGET acna_soak)
    # 20 seconds of audio: exercises the event queue, parameter publishing and
    # voice churn on every CI run. Full soak runs are a manual step.
    add_test(NAME soak_short COMMAND acna_soak --seconds 20 --quiet)
  endif()
endif()
