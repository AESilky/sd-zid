cmake_minimum_required(VERSION 3.13.0)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

set(VERSION "1.0")
set(NAME_BASE "z80disasm")

project(z80disasm VERSION ${VERSION} LANGUAGES C)

# Detect if z80util is built standalone (Linux CLI) or included via add_subdirectory (RP2350)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(Z80UTIL_STANDALONE ON)
else()
  set(Z80UTIL_STANDALONE OFF)
endif()

if(Z80UTIL_STANDALONE)
  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    message(STATUS "Building in Debug mode. (EAS)")
    add_compile_options(
      -O0     # No optimizations
    )
  elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    message(STATUS "Building in Release mode. (EAS)")
    add_compile_options(
      -O2     # Fully Optimize
    )
    add_compile_definitions(NDEBUG)
  else()
    message(STATUS "Building with unknown configuration: ${CMAKE_BUILD_TYPE}")
  endif()

  add_compile_options(
    -Wall
    -Wno-format               # int != int32_t as far as the compiler is concerned
    -Wno-uninitialized
    #-H                       # list include header paths
  )
  add_compile_definitions(
    XYZZY=42
  )

  # Locate SLRE from environment variable SLRE_DIR or -DSLRE_DIR=...
  if(NOT DEFINED SLRE_DIR AND DEFINED ENV{SLRE_DIR})
    set(SLRE_DIR "$ENV{SLRE_DIR}" CACHE PATH "Path to SLRE library")
  endif()

  if(NOT SLRE_DIR OR NOT EXISTS "${SLRE_DIR}/slre.c")
    message(FATAL_ERROR
      "SLRE library not found. Set the SLRE_DIR environment variable "
      "(e.g., export SLRE_DIR=/path/to/slre) or pass -DSLRE_DIR=/path/to/slre."
    )
  endif()

  # Register the 'slre' target before 'src' so z80util targets can link against it
  if(EXISTS "${SLRE_DIR}/CMakeLists.txt")
    add_subdirectory("${SLRE_DIR}" "${CMAKE_BINARY_DIR}/slre")
  else()
    add_library(slre STATIC "${SLRE_DIR}/slre.c")
    target_include_directories(slre PUBLIC "${SLRE_DIR}")
  endif()
endif()

# Use 'target_include_directories' rather than 'include_directories' except for the main include dir.
include_directories(
  ${CMAKE_CURRENT_LIST_DIR}/src/include
)

#
# Build the subdirectories
#
add_subdirectory(src)

if(Z80UTIL_STANDALONE)
  add_subdirectory(test)
endif()
