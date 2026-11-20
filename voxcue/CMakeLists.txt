cmake_minimum_required(VERSION 3.22)
project(VoxCue VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(VOX_BUILD_TESTS "Build core unit tests" ON)
option(VOX_BUILD_TOOLS "Build the offline voxcue-cli tool" ON)
option(VOX_BUILD_PLUGIN "Build the JUCE plugin (VST3 + Standalone)" OFF)

add_library(voxcore STATIC
    core/src/Scales.cpp
    core/src/PitchTracker.cpp
    core/src/NoteTracker.cpp
    core/src/Chords.cpp
    core/src/Triggers.cpp
    core/src/Expression.cpp
    core/src/Calibration.cpp
    core/src/Engine.cpp)
target_include_directories(voxcore PUBLIC core/include)
if(MSVC)
  target_compile_options(voxcore PRIVATE /W4)
else()
  target_compile_options(voxcore PRIVATE -Wall -Wextra -O2)
endif()

if(VOX_BUILD_TESTS)
  enable_testing()
  foreach(t pitch triggers expression calibration engine realism)
    add_executable(test_${t} tests/test_${t}.cpp)
    target_link_libraries(test_${t} PRIVATE voxcore)
    target_include_directories(test_${t} PRIVATE tests)
    add_test(NAME ${t} COMMAND test_${t})
  endforeach()
endif()

if(VOX_BUILD_TOOLS)
  add_executable(voxcue-cli tools/voxcue_cli.cpp)
  target_link_libraries(voxcue-cli PRIVATE voxcore)
  target_include_directories(voxcue-cli PRIVATE tools)
  if(MSVC)
    target_compile_options(voxcue-cli PRIVATE /W4)
  else()
    target_compile_options(voxcue-cli PRIVATE -Wall -Wextra -O2)
  endif()
endif()

if(VOX_BUILD_PLUGIN)
  add_subdirectory(plugin)
endif()
