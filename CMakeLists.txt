cmake_minimum_required(VERSION 3.22)

# --- Apple Silicon / macOS settings (must be set before project()) -----------
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum macOS version")
    if(NOT CMAKE_OSX_ARCHITECTURES)
        # Native ARM64 only. No Rosetta / x86_64 slice for the main application.
        set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architectures" FORCE)
    endif()
endif()

project(LiveRig VERSION 0.1.0 LANGUAGES C CXX)

if(WIN32 AND NOT MSVC)
    message(FATAL_ERROR "On Windows build LiveRig with Visual Studio 2022 (MSVC). JUCE does not support MinGW.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(LIVERIG_BUILD_APP   "Build the LiveRig GUI application" ON)
option(LIVERIG_BUILD_PROBE "Build the liverig-probe command-line tool" ON)
option(LIVERIG_BUILD_TESTS "Build automated tests" ON)

# --- JUCE --------------------------------------------------------------------
# Resolution order: -DLIVERIG_JUCE_DIR=..., then external/JUCE, then FetchContent.
set(LIVERIG_JUCE_VERSION "9.0.6")
set(LIVERIG_JUCE_DIR "" CACHE PATH "Path to a JUCE ${LIVERIG_JUCE_VERSION} checkout")

if(LIVERIG_JUCE_DIR)
    add_subdirectory(${LIVERIG_JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE EXCLUDE_FROM_ALL)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE/CMakeLists.txt)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE ${CMAKE_BINARY_DIR}/JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${LIVERIG_JUCE_VERSION}
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

include(cmake/LiveRigEngine.cmake)

if(LIVERIG_BUILD_PROBE)
    add_subdirectory(src/probe)
endif()

if(LIVERIG_BUILD_APP)
    add_subdirectory(src/app)
endif()

if(LIVERIG_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
