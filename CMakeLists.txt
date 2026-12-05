cmake_minimum_required(VERSION 3.22)
project(SampleDicer VERSION 1.6.1 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
  add_subdirectory(JUCE)
else()
  message(FATAL_ERROR "JUCE not found. Clone it into ./JUCE")
endif()

set(vst3_auto_manifest TRUE)

option(SAMPLEDICER_BUILD_TESTS "Build the Sample Dicer unit test runner" OFF)
option(SAMPLEDICER_INSTALL_AFTER_BUILD "Copy built plug-ins into the system plug-in folder" OFF)

include(CTest)

juce_add_plugin(SampleDicer COMPANY_NAME "Ilya Orange" BUNDLE_ID com.sampledicer.plugin
  PLUGIN_MANUFACTURER_CODE SmDc PLUGIN_CODE Sdcr FORMATS AU VST3 Standalone
  PRODUCT_NAME "Sample Dicer" IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_AUTO_MANIFEST ${vst3_auto_manifest}
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/SampleDicerIcon.png")
include(FetchContent)
find_package(SQLite3 QUIET)
if(NOT SQLite3_FOUND)
    message(STATUS "SQLite3 not found on system; fetching amalgamation...")
    FetchContent_Declare(
        sqlite3_amalgamation
        URL https://www.sqlite.org/2024/sqlite-amalgamation-3460100.zip
        URL_HASH SHA256=77823cb110929c2bcb0f5d48e4833b5c59a8a6e40cdea3936b99e199dbbe5784
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(sqlite3_amalgamation)

    add_library(sqlite3_amalgamation_target STATIC
        "${sqlite3_amalgamation_SOURCE_DIR}/sqlite3.c")
    target_include_directories(sqlite3_amalgamation_target PUBLIC
        "${sqlite3_amalgamation_SOURCE_DIR}")
    add_library(SQLite3::SQLite3 ALIAS sqlite3_amalgamation_target)
endif()

juce_generate_juce_header(SampleDicer)
target_sources(SampleDicer PRIVATE
  Source/PluginProcessor.cpp Source/PluginProcessor.h
  Source/PluginEditor.cpp Source/PluginEditor.h
  Source/Engine/DicerEngine.cpp Source/Engine/DicerEngine.h Source/Engine/EngineTypes.h
  Source/Engine/ResamplingVoice.cpp Source/Engine/ResamplingVoice.h
  Source/Engine/SampleExchange.cpp Source/Engine/SampleExchange.h
  Source/Services/SampleLoader.cpp Source/Services/SampleLoader.h
  Source/Services/StateCodec.cpp Source/Services/StateCodec.h
  Source/Services/OfflineExporter.cpp Source/Services/OfflineExporter.h
  Source/Engine/RenderTypes.h
  Source/Database/SampleDatabase.cpp Source/Database/SampleDatabase.h
  Source/Database/SampleScanner.cpp Source/Database/SampleScanner.h
  Source/UI/Theme.cpp Source/UI/Theme.h
  Source/UI/Controls.cpp Source/UI/Controls.h
  Source/UI/SlotView.cpp Source/UI/SlotView.h
  Source/UI/UiSettings.cpp Source/UI/UiSettings.h
  Source/UI/Dialogs.h
  Source/UI/SampleBrowserModalComponent.cpp Source/UI/SampleBrowserModalComponent.h)
target_compile_definitions(SampleDicer PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_include_directories(SampleDicer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_link_libraries(SampleDicer PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_gui_extra SQLite3::SQLite3 PUBLIC
  juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

if(APPLE)
  foreach(bundle_target SampleDicer_AU SampleDicer_VST3 SampleDicer_Standalone)
    add_custom_command(TARGET ${bundle_target} PRE_LINK
      COMMAND /bin/sh -c "/usr/bin/xattr -dr com.apple.FinderInfo \"$<TARGET_BUNDLE_DIR:${bundle_target}>\" 2>/dev/null || true"
      COMMAND /bin/sh -c "/usr/bin/xattr -cr \"$<TARGET_BUNDLE_DIR:${bundle_target}>\" 2>/dev/null || true"
      VERBATIM)
    add_custom_command(TARGET ${bundle_target} POST_BUILD
      COMMAND /bin/sh -c "/usr/bin/xattr -dr com.apple.FinderInfo \"$<TARGET_BUNDLE_DIR:${bundle_target}>\" 2>/dev/null || true"
      COMMAND /bin/sh -c "/usr/bin/xattr -cr \"$<TARGET_BUNDLE_DIR:${bundle_target}>\" 2>/dev/null || true"
      COMMAND /usr/bin/codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:${bundle_target}>"
      VERBATIM)
  endforeach()

  set(vst3_install_dir "/Library/Audio/Plug-Ins/VST3")
  set(user_vst3_install_dir "$ENV{HOME}/Library/Audio/Plug-Ins/VST3")
  if(SAMPLEDICER_INSTALL_AFTER_BUILD)
    add_custom_command(TARGET SampleDicer_VST3 POST_BUILD
      COMMAND /bin/sh -c "if [ -w \"${vst3_install_dir}\" ]; then rm -rf \"${vst3_install_dir}/Sample Dicer.vst3\" 2>/dev/null && cp -R \"$<TARGET_BUNDLE_DIR:SampleDicer_VST3>\" \"${vst3_install_dir}/\" 2>/dev/null; elif [ -d \"${user_vst3_install_dir}\" ]; then rm -rf \"${user_vst3_install_dir}/Sample Dicer.vst3\" 2>/dev/null && cp -R \"$<TARGET_BUNDLE_DIR:SampleDicer_VST3>\" \"${user_vst3_install_dir}/\" 2>/dev/null; fi || true"
      COMMENT "Copying VST3 to audio plugins directory"
      VERBATIM)
  endif()
elseif(WIN32 AND MSVC AND NOT DEFINED ENV{CI})
  if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(vst3_install_dir "$ENV{CommonProgramW6432}/VST3")
  else()
    set(vst3_install_dir "$ENV{CommonProgramFiles(x86)}/VST3")
  endif()
  if(SAMPLEDICER_INSTALL_AFTER_BUILD)
    add_custom_command(TARGET SampleDicer_VST3 POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory "${vst3_install_dir}"
      COMMAND ${CMAKE_COMMAND} -E rm -rf "${vst3_install_dir}/Sample Dicer.vst3"
      COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_BUNDLE_DIR:SampleDicer_VST3>"
              "${vst3_install_dir}/Sample Dicer.vst3"
      COMMENT "Installing VST3 to ${vst3_install_dir}"
      VERBATIM)
  endif()
endif()

if(SAMPLEDICER_BUILD_TESTS AND BUILD_TESTING)
  juce_add_console_app(SampleDicerTests PRODUCT_NAME "SampleDicerTests")
  juce_generate_juce_header(SampleDicerTests)
  target_sources(SampleDicerTests PRIVATE
    Tests/Main.cpp
    Tests/EngineTimingTests.cpp
    Tests/ResamplingTests.cpp
    Tests/SampleExchangeTests.cpp
    Tests/StateRestoreTests.cpp
    Tests/ExportTests.cpp
    Tests/DatabaseScanTests.cpp
    Tests/AuditionTests.cpp
    Source/PluginProcessor.cpp Source/PluginProcessor.h
    Source/PluginEditor.cpp Source/PluginEditor.h
    Source/Engine/DicerEngine.cpp
    Source/Engine/DicerEngine.h
    Source/Engine/EngineTypes.h
    Source/Engine/RenderTypes.h
    Source/Engine/ResamplingVoice.cpp
    Source/Engine/ResamplingVoice.h
    Source/Engine/SampleExchange.cpp
    Source/Engine/SampleExchange.h
    Source/Services/SampleLoader.cpp
    Source/Services/SampleLoader.h
    Source/Services/StateCodec.cpp
    Source/Services/StateCodec.h
    Source/Services/OfflineExporter.cpp
    Source/Services/OfflineExporter.h
    Source/Database/SampleDatabase.cpp Source/Database/SampleDatabase.h
    Source/Database/SampleScanner.cpp Source/Database/SampleScanner.h
    Source/UI/Theme.cpp Source/UI/Theme.h
    Source/UI/Controls.cpp Source/UI/Controls.h
    Source/UI/SlotView.cpp Source/UI/SlotView.h
    Source/UI/UiSettings.cpp Source/UI/UiSettings.h
    Source/UI/Dialogs.h
    Source/UI/SampleBrowserModalComponent.cpp Source/UI/SampleBrowserModalComponent.h)
  target_include_directories(SampleDicerTests PRIVATE Source)
  target_compile_definitions(SampleDicerTests PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_STANDALONE_APPLICATION=1 JUCE_UNIT_TESTS=1 JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="Sample Dicer" JucePlugin_VersionString="${PROJECT_VERSION}")
  target_link_libraries(SampleDicerTests PRIVATE
    juce::juce_audio_utils juce::juce_dsp juce::juce_gui_extra
    SQLite3::SQLite3
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

  # Tests keep DicerEngine and the processor on the stack, like real hosts do with
  # heap-allocated instances; their inline glitch buffers need more than the 1 MB
  # Windows default, matching the 8 MB stack macOS gives a thread by default.
  if(MSVC)
    target_link_options(SampleDicerTests PRIVATE /STACK:8388608)
  endif()

  add_test(NAME EngineTiming COMMAND SampleDicerTests --suite EngineTiming)
  add_test(NAME Resampling COMMAND SampleDicerTests --suite Resampling)
  add_test(NAME SampleExchange COMMAND SampleDicerTests --suite SampleExchange)
  add_test(NAME StateRestore COMMAND SampleDicerTests --suite StateRestore)
  add_test(NAME Export COMMAND SampleDicerTests --suite Export)
  add_test(NAME DatabaseScan COMMAND SampleDicerTests --suite DatabaseScan)
  add_test(NAME Audition COMMAND SampleDicerTests --suite Audition)
endif()
