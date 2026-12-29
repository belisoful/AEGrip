cmake_minimum_required(VERSION 3.24)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" AEGRIP_VERSION_TEXT)
string(STRIP "${AEGRIP_VERSION_TEXT}" AEGRIP_VERSION_TEXT)

project(AEGrip
  VERSION ${AEGRIP_VERSION_TEXT}
  DESCRIPTION "A C++20 framework for After Effects and Premiere Pro effects"
  LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(AEGRIP_BUILD_TESTS "Build the test suite" ON)
option(AEGRIP_BUILD_PLUGINS "Build the sample plug-ins" ON)
option(AEGRIP_BUILD_PROBES "Build the probes for the live runs" ON)
option(AEGRIP_BUILD_MINIHOST "Build the mini host, which the tests use too" ON)
option(AEGRIP_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(AEGRIP_COVERAGE "Instrument for source-based coverage" OFF)
option(AEGRIP_FULL_DEBUG_INFO "Write full debug information, which makes the build folder several times larger" OFF)
set(AEGRIP_SANITIZER "" CACHE STRING "Sanitizers to enable: address, thread, undefined (semicolon separated)")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "13.5" CACHE STRING "Minimum macOS version" FORCE)
endif()

include(AEGripCompiler)
include(AEGripKernels)
include(AEGripSDK)
include(AEGripPlugin)

add_subdirectory(src)
if(TARGET AEGrip::bridge AND (APPLE OR WIN32))
  if(AEGRIP_BUILD_PLUGINS)
    add_subdirectory(plugins)
  endif()
  if(AEGRIP_BUILD_PROBES)
    add_subdirectory(probes)
  endif()
  if(AEGRIP_BUILD_MINIHOST)
    add_subdirectory(tests/minihost)
  endif()
endif()

if(AEGRIP_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
