cmake_minimum_required(VERSION 3.22)

project(AcnaPlaitbox
        VERSION 0.6.0
        DESCRIPTION "ACNA PLAITBOX - autonomous generative music workstation"
        LANGUAGES C CXX)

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
option(ACNA_BUILD_PLUGIN "Build the JUCE standalone app and VST3 plugin" ON)
option(ACNA_BUILD_PLUGIN_SMOKE "Build the headless plugin smoke test" ON)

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
  Source/Core/AiffWriter.cpp
  Source/Core/ModelCatalog.cpp
  Source/Core/ZipWriter.cpp
  Source/Capture/Chronicle.cpp
  Source/Export/MidiWriter.cpp
  Source/Export/ProjectArchive.cpp
  Source/Export/OfflineRenderer.cpp
  Source/Generation/Musical.cpp
  Source/Generation/GenerativeEngine.cpp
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

  add_executable(acna_generate Tools/generate/main.cpp)
  target_link_libraries(acna_generate PRIVATE acna_core)

  add_executable(acna_soak Tools/soak/main.cpp)
  target_link_libraries(acna_soak PRIVATE acna_core)
  if(WIN32)
    target_link_libraries(acna_soak PRIVATE psapi)
  endif()
endif()

# ---------------------------------------------------------------------------
# JUCE application / plugin targets
#
# JUCE is pinned and fetched at configure time rather than vendored: the source
# is ~28 MB and would dominate the repository for no benefit. The hash makes
# the download reproducible.
# ---------------------------------------------------------------------------

if(ACNA_BUILD_PLUGIN)
  include(FetchContent)

  FetchContent_Declare(JUCE
    URL https://codeload.github.com/juce-framework/JUCE/zip/refs/tags/9.0.6
    URL_HASH SHA256=08d5a79bb59c6a9a8856215ff0cb3465a14dec33406fde2e4404626b3efcab21
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

  set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(JUCE)

  set(ACNA_JUCE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    # No VST2 version of this plugin has ever existed, so VST3 does not need to
    # advertise itself as a VST2 replacement (and JUCE warns loudly if it does).
    JUCE_VST3_CAN_REPLACE_VST2=0)

  juce_add_plugin(AcnaPlaitbox
    COMPANY_NAME "ACNA Audio"
    BUNDLE_ID "audio.acna.plaitbox"
    PLUGIN_MANUFACTURER_CODE Acna
    PLUGIN_CODE AcPb
    PRODUCT_NAME "ACNA PLAITBOX"
    DESCRIPTION "16-voice generative music workstation"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    PLUGIN_CATEGORY "Instrument"
    VST3_CATEGORIES "Instrument"
    FORMATS VST3 Standalone
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED FALSE
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/acna-icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/acna-icon.png"
    )

  target_sources(AcnaPlaitbox PRIVATE
    Source/Plugin/PluginProcessor.cpp
    Source/Plugin/PluginEditor.cpp)

  target_link_libraries(AcnaPlaitbox PRIVATE
    acna_core
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_extra)

  target_compile_definitions(AcnaPlaitbox PRIVATE ${ACNA_JUCE_DEFINITIONS})
  if(MSVC)
    target_compile_options(AcnaPlaitbox PRIVATE /utf-8)
  endif()
  target_include_directories(AcnaPlaitbox PRIVATE Source)
  set_target_properties(AcnaPlaitbox PROPERTIES FOLDER "App")

  # Release packaging: bundles the standalone and VST3 into a versioned ZIP.
  add_custom_target(acna_package
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${CMAKE_BINARY_DIR}/package"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/package/standalone"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/package/vst3"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_BINARY_DIR}/AcnaPlaitbox_artefacts/$<CONFIG>/Standalone"
            "${CMAKE_BINARY_DIR}/package/standalone"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_BINARY_DIR}/AcnaPlaitbox_artefacts/$<CONFIG>/VST3"
            "${CMAKE_BINARY_DIR}/package/vst3"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/README.md"
            "${CMAKE_BINARY_DIR}/package/README.md"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
            "${CMAKE_BINARY_DIR}/package/THIRD_PARTY_NOTICES.md"
    COMMAND ${CMAKE_COMMAND} -E tar "cf"
            "${CMAKE_BINARY_DIR}/ACNA-PLAITBOX-${PROJECT_VERSION}-$<CONFIG>.zip"
            --format=zip -- package
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    DEPENDS AcnaPlaitbox_Standalone AcnaPlaitbox_VST3
    COMMENT "Packaging ACNA PLAITBOX ${PROJECT_VERSION}")

  # ---------------------------------------------------------------------
  # Windows installer (NSIS). The application goes into Program Files and
  # the VST3 into the shared Common Files\VST3 folder, which is where hosts
  # scan by default. Build with:
  #
  #   cmake --build build --config Release --target AcnaPlaitbox_Standalone
  #   cpack --config build/CPackConfig.cmake -C Release -G NSIS
  # ---------------------------------------------------------------------
  install(TARGETS AcnaPlaitbox_Standalone
          RUNTIME DESTINATION "."
          COMPONENT Application)

  install(FILES
            "${CMAKE_SOURCE_DIR}/README.md"
            "${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
          DESTINATION "."
          COMPONENT Documentation)

  # The VST3 bundle is embedded directly into the installer and copied into the
  # shared VST3 folder by NSIS (CPack forbids absolute install destinations).
  #
  # CPack rewrites double quotes in these snippets, so the source path is staged
  # into a space-free folder and read with a wildcard (no quoting needed).
  set(ACNA_NSIS_STAGE "$ENV{PUBLIC}/acna_plaitbox_stage")
  file(TO_CMAKE_PATH "${ACNA_NSIS_STAGE}" ACNA_NSIS_STAGE)
  file(TO_NATIVE_PATH "${ACNA_NSIS_STAGE}" ACNA_NSIS_STAGE_NATIVE)
  add_custom_target(acna_installer_stage
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${ACNA_NSIS_STAGE}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${ACNA_NSIS_STAGE}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_BINARY_DIR}/AcnaPlaitbox_artefacts/Release/VST3/ACNA PLAITBOX.vst3"
            "${ACNA_NSIS_STAGE}/ACNA PLAITBOX.vst3"
    DEPENDS AcnaPlaitbox_VST3
    COMMENT "Staging VST3 for the installer")

  # NSIS resolves File patterns at compile time and needs native separators; the
  # backslashes must be doubled so CPackConfig parses.
  string(REPLACE "\\" "\\\\" ACNA_NSIS_STAGE_ESCAPED "${ACNA_NSIS_STAGE_NATIVE}")
  set(ACNA_NSIS_STAGE_GLOB "${ACNA_NSIS_STAGE_ESCAPED}\\\\ACNA*")

  set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS "
    CreateDirectory $COMMONFILES64/VST3
    SetOutPath $COMMONFILES64/VST3
    File /r ${ACNA_NSIS_STAGE_GLOB}
    SetOutPath $INSTDIR
  ")
  set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS "
    RMDir /r $COMMONFILES64/VST3/ACNA*
  ")

  set(CPACK_PACKAGE_NAME "ACNA PLAITBOX")
  set(CPACK_PACKAGE_VENDOR "ACNA")
  set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
  set(CPACK_PACKAGE_INSTALL_DIRECTORY "ACNA PLAITBOX")
  set(CPACK_PACKAGE_FILE_NAME "ACNA-PLAITBOX-${PROJECT_VERSION}-win64")
  set(CPACK_NSIS_DISPLAY_NAME "ACNA PLAITBOX")
  set(CPACK_NSIS_PACKAGE_NAME "ACNA PLAITBOX ${PROJECT_VERSION}")
  set(CPACK_NSIS_INSTALLED_ICON_NAME "ACNA PLAITBOX.exe")
  set(CPACK_NSIS_MENU_LINKS "ACNA PLAITBOX.exe" "ACNA PLAITBOX")
  set(CPACK_NSIS_MUI_FINISHPAGE_RUN "ACNA PLAITBOX.exe")
  set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
  set(CPACK_NSIS_MODIFY_PATH OFF)
  set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_SOURCE_DIR}/Assets/acna-audio.ico")
  set(CPACK_NSIS_MUI_UNIICON "${CMAKE_CURRENT_SOURCE_DIR}/Assets/acna-audio.ico")
  set(CPACK_PACKAGE_ICON "${CMAKE_CURRENT_SOURCE_DIR}/Assets/acna-audio.ico")
  set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES.md")
  set(CPACK_OUTPUT_FILE_PREFIX "${CMAKE_BINARY_DIR}")
  # Only ship our components. JUCE registers its own header install rules, which
  # would otherwise end up in the installer.
  set(CPACK_COMPONENTS_ALL "Application;Documentation")
  set(CPACK_GENERATOR "NSIS")
  include(CPack)

  # Headless verification of the plugin glue: instantiate the processor, render
  # MIDI, and round-trip the state without opening a window.
  if(ACNA_BUILD_PLUGIN_SMOKE)
    juce_add_console_app(acna_plugin_smoke PRODUCT_NAME "ACNA PLAITBOX Smoke Test")
    target_sources(acna_plugin_smoke PRIVATE
      Tools/plugin_smoke/main.cpp
      Source/Plugin/PluginProcessor.cpp
      Source/Plugin/PluginEditor.cpp)
    target_link_libraries(acna_plugin_smoke PRIVATE
      acna_core
      juce::juce_audio_utils
      juce::juce_audio_processors
      juce::juce_dsp
      juce::juce_gui_extra)
    target_compile_definitions(acna_plugin_smoke PRIVATE ${ACNA_JUCE_DEFINITIONS})
    if(MSVC)
      target_compile_options(acna_plugin_smoke PRIVATE /utf-8)
    endif()
    target_include_directories(acna_plugin_smoke PRIVATE Source Source/Plugin)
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

  if(TARGET acna_plugin_smoke)
    add_test(NAME plugin_smoke COMMAND acna_plugin_smoke)
  endif()
endif()
