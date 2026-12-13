# SPDX-License-Identifier: Apache-2.0
# Copyright 2021 Aristocratos and btop contributors
# Copyright 2026 btop_service contributors
# Modified 2026 for btop_service: Linux-only HTTP service build and LTO fallback.

cmake_minimum_required(VERSION 3.25)

if("${CMAKE_CURRENT_SOURCE_DIR}" STREQUAL "${CMAKE_CURRENT_BINARY_DIR}")
  message(FATAL_ERROR "In-source builds are not allowed")
endif()

project("btop_service"
  VERSION 1.4.11
  DESCRIPTION "A resource monitor HTTP service based on btop"
  HOMEPAGE_URL "https://github.com/aristocratos/btop"
  LANGUAGES C CXX
)

include(CheckIPOSupported)

if(NOT LINUX)
  message(FATAL_ERROR "btop_service currently supports Linux only")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_COLOR_DIAGNOSTICS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BTOP_GPU "Enable GPU support" ON)

if(CMAKE_BUILD_TYPE MATCHES "Rel(ease|WithDebInfo)")
  option(BTOP_LTO "Enable LTO" ON)
else()
  option(BTOP_LTO "Enable LTO" OFF)
endif()

add_library(btop_core STATIC
  src/btop_config.cpp
  src/btop_log.cpp
  src/btop_shared.cpp
  src/btop_tools.cpp
  src/linux/btop_collect.cpp
  src/service_runtime.cpp
)

if(BTOP_LTO)
  check_ipo_supported(RESULT BTOP_LTO_SUPPORTED OUTPUT BTOP_LTO_DIAGNOSTIC)
  if(BTOP_LTO_SUPPORTED)
    set_target_properties(btop_core PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
  else()
    message(STATUS "LTO disabled: ${BTOP_LTO_DIAGNOSTIC}")
    set(BTOP_LTO OFF)
  endif()
endif()

if(BTOP_GPU)
  add_subdirectory(src/linux/intel_gpu_top)
  target_compile_definitions(btop_core PUBLIC GPU_SUPPORT)
endif()

execute_process(
  COMMAND "git" "rev-parse" "--short" "HEAD"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  OUTPUT_VARIABLE GIT_COMMIT
  OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
set(CONFIGURE_COMMAND "cmake -DBTOP_GPU=${BTOP_GPU}")
get_filename_component(CXX_COMPILER_BASENAME "${CMAKE_CXX_COMPILER}" NAME)
set(COMPILER "${CXX_COMPILER_BASENAME}")
set(COMPILER_VERSION "${CMAKE_CXX_COMPILER_VERSION}")
configure_file(src/config.h.in ${CMAKE_CURRENT_BINARY_DIR}/config.h @ONLY IMMEDIATE)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

include(CheckCXXSourceCompiles)
include(CheckCXXSymbolExists)

check_cxx_source_compiles(
  "
  #include <version>
  #if __cpp_lib_optional < 202110L
  #error \"Missing __cpp_lib_optional < 202110L\"
  #endif
  int main() { return 0; }
  "
  HAS_CXX_OPTIONAL_MONADS
)
if(NOT HAS_CXX_OPTIONAL_MONADS)
  message(FATAL_ERROR "The compiler doesn't support std::optional::and_then")
endif()
check_cxx_symbol_exists("__cpp_lib_expected" "version" HAS_CXX_EXPECTED)
if(NOT HAS_CXX_EXPECTED)
  message(FATAL_ERROR "The compiler doesn't support std::expected")
endif()
check_cxx_symbol_exists("__cpp_lib_ranges" "version" HAS_CXX_RANGES)
if(NOT HAS_CXX_RANGES)
  message(FATAL_ERROR "The compiler doesn't support std::ranges")
endif()
check_cxx_symbol_exists("__cpp_lib_string_contains" "version" HAS_CXX_STRING_CONTAINS)
if(NOT HAS_CXX_STRING_CONTAINS)
  message(FATAL_ERROR "The compiler doesn't support std::string::contains")
endif()

target_compile_options(btop_core PUBLIC -Wall -Wextra -Wpedantic)
target_compile_options(btop_core PUBLIC -fstack-clash-protection)

include(CheckCXXCompilerFlag)

check_cxx_compiler_flag(-fstack-protector HAS_FSTACK_PROTECTOR)
if(HAS_FSTACK_PROTECTOR)
  target_compile_options(btop_core PUBLIC -fstack-protector)
endif()
check_cxx_compiler_flag(-fcf-protection HAS_FCF_PROTECTION)
if(HAS_FCF_PROTECTION)
  target_compile_options(btop_core PUBLIC -fcf-protection)
endif()

target_compile_definitions(btop_core PUBLIC
  FMT_HEADER_ONLY
  _FILE_OFFSET_BITS=64
  $<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>
)

target_include_directories(btop_core PUBLIC src)
target_include_directories(btop_core SYSTEM PUBLIC include)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(btop_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

add_library(btop_http STATIC src/service_http.cpp src/service_security.cpp)
target_include_directories(btop_http PUBLIC src)
target_compile_options(btop_http PRIVATE -Wall -Wextra -Wpedantic)

add_library(btop_metrics STATIC src/service_metrics.cpp)
target_link_libraries(btop_metrics PUBLIC btop_core)

add_executable(btop_service src/service_main.cpp)
target_link_libraries(btop_service PRIVATE btop_metrics btop_http)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_link_options(btop_service PRIVATE $<$<CONFIG:Release>:-s>)
endif()

if(BTOP_LTO)
  set_target_properties(btop_http btop_metrics btop_service PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
endif()

install(TARGETS btop_service RUNTIME)
install(FILES LICENSE NOTICE README.md README.en.md API.md API.en.md THIRD_PARTY_NOTICES.md
  DESTINATION "share/doc/btop_service"
)
install(FILES .env.example
  DESTINATION "share/doc/btop_service"
)
install(FILES .env.example
  DESTINATION "bin"
  RENAME ".env.example"
)
install(PROGRAMS generate-env.sh
  DESTINATION "bin"
)

include(CTest)
if(BUILD_TESTING)
  add_executable(service_tests tests/service_tests.cpp)
  target_link_libraries(service_tests PRIVATE btop_http btop_metrics)
  add_test(NAME service_tests COMMAND service_tests)
endif()
