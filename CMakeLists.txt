cmake_minimum_required(VERSION 3.24)
project(caldera VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CALDERA_BUILD_TESTS "Build CALDERA tests" ON)
option(CALDERA_BUILD_BENCHMARKS "Build CALDERA benchmarks" ON)
set(CALDERA_SANITIZER "" CACHE STRING "Sanitizer: thread, address, undefined or empty")

find_package(Threads REQUIRED)

if(CALDERA_SANITIZER)
  if(CALDERA_SANITIZER STREQUAL "thread")
    set(CALDERA_SAN_FLAGS -fsanitize=thread -fno-omit-frame-pointer -g)
  elseif(CALDERA_SANITIZER STREQUAL "address")
    set(CALDERA_SAN_FLAGS -fsanitize=address -fno-omit-frame-pointer -g)
  elseif(CALDERA_SANITIZER STREQUAL "undefined")
    set(CALDERA_SAN_FLAGS -fsanitize=undefined -fno-omit-frame-pointer -g)
  else()
    message(FATAL_ERROR "Unknown CALDERA_SANITIZER: ${CALDERA_SANITIZER}")
  endif()
  add_compile_options(${CALDERA_SAN_FLAGS})
  add_link_options(${CALDERA_SAN_FLAGS})
endif()

add_library(caldera
  src/runtime/common.cpp
  src/runtime/task.cpp
  src/runtime/runtime.cpp
  src/scheduler/scheduler.cpp
  src/scheduler/centralized.cpp
  src/memory/allocators.cpp
  src/topology/topology.cpp
  src/profiler/profiler.cpp
)
add_library(caldera::caldera ALIAS caldera)
target_include_directories(caldera PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(caldera PUBLIC Threads::Threads)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(caldera PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if(CALDERA_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(CALDERA_BUILD_BENCHMARKS)
  add_subdirectory(benchmarks)
endif()
