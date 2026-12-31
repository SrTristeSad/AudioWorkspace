cmake_minimum_required(VERSION 3.22)
project(AudioWorkspace VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(AW_WITH_TRACKTION "Build the actual Tracktion adapter" ON)
set(AW_TRACKTION_SOURCE_DIR "" CACHE PATH "Optional unmodified Tracktion Engine checkout")
add_library(aw_project src/project.cpp src/pad_voice.cpp src/beat_grid.cpp src/track_effect.cpp src/project_store.cpp src/project_history.cpp src/media.cpp)
target_include_directories(aw_project PUBLIC include)
enable_testing()
add_executable(aw_project_tests tests/project_tests.cpp)
target_link_libraries(aw_project_tests PRIVATE aw_project)
add_test(NAME aw_project_tests COMMAND aw_project_tests)
add_executable(aw_pad_tests tests/pad_voice_tests.cpp)
target_link_libraries(aw_pad_tests PRIVATE aw_project)
add_test(NAME aw_pad_tests COMMAND aw_pad_tests)
add_executable(aw_grid_tests tests/beat_grid_tests.cpp)
target_link_libraries(aw_grid_tests PRIVATE aw_project)
add_test(NAME aw_grid_tests COMMAND aw_grid_tests)
add_executable(aw_store_tests tests/project_store_tests.cpp)
target_link_libraries(aw_store_tests PRIVATE aw_project)
add_test(NAME aw_store_tests COMMAND aw_store_tests)
add_executable(aw_media_tests tests/media_tests.cpp)
target_link_libraries(aw_media_tests PRIVATE aw_project)
add_test(NAME aw_media_tests COMMAND aw_media_tests)
if(AW_WITH_TRACKTION)
  set(TE_ADD_EXAMPLES OFF CACHE BOOL "" FORCE)
  if(AW_TRACKTION_SOURCE_DIR)
    add_subdirectory("${AW_TRACKTION_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/tracktion")
  else()
    include(FetchContent)
    # The upstream JUCE submodule uses an SSH URL. Fetch the exact revision
    # independently over HTTPS so CI needs neither SSH credentials nor a fork.
    FetchContent_Declare(juce
      GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
      GIT_TAG f01dd340875e9858201327f703ea0ecea26a1623
      GIT_SUBMODULES "")
    FetchContent_MakeAvailable(juce)
    FetchContent_Declare(tracktion_engine
      GIT_REPOSITORY https://github.com/Tracktion/tracktion_engine.git
      GIT_TAG f222a3b23ccf4d3ffd4abe1c5eea9ae5e75b76d2
      GIT_SUBMODULES "")
    FetchContent_MakeAvailable(tracktion_engine)
  endif()
  juce_add_console_app(aw_engine_probe PRODUCT_NAME "Audio Workspace Engine Probe")
  target_sources(aw_engine_probe PRIVATE src/tracktion_session.cpp apps/engine_probe.cpp)
  target_link_libraries(aw_engine_probe PRIVATE aw_project
    tracktion::tracktion_engine tracktion::tracktion_core tracktion::tracktion_graph
    juce::juce_audio_devices juce::juce_audio_utils juce::juce_gui_basics)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(aw_engine_probe PRIVATE atomic)
  endif()
  add_test(NAME aw_hosted_pad_test COMMAND aw_engine_probe --self-test)
  set_tests_properties(aw_hosted_pad_test PROPERTIES TIMEOUT 90)
  target_compile_definitions(aw_engine_probe PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1 TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1)
endif()
