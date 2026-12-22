cmake_minimum_required(VERSION 3.20)
project(Parallel-Finding-Pattern-Algorithms VERSION 1.2.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "psearch requires a 64-bit toolchain")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug or Release" FORCE)
endif()
option(PSEARCH_OPENMP "Build psearch with OpenMP and also build a separate psearch-seq" ON)
option(PSEARCH_SANITIZE "AddressSanitizer and UndefinedBehaviorSanitizer (GCC/Clang)" OFF)
option(PSEARCH_LARGE_TESTS "Stream a sparse input larger than 4 GiB in CTest" OFF)
include(CTest)
find_package(Threads REQUIRED)
if(PSEARCH_OPENMP)
  find_package(OpenMP 3.0 REQUIRED COMPONENTS CXX)
endif()
string(TOUPPER "${CMAKE_BUILD_TYPE}" BUILD_KIND)
set(PS_FLAGS "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${BUILD_KIND}}")
string(STRIP "${PS_FLAGS}" PS_FLAGS)
configure_file(cmake/build_info.hpp.in generated/psearch/build_info.hpp @ONLY)
if(MSVC)
  add_compile_options(/W4 /utf-8 /permissive-)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()
if(PSEARCH_SANITIZE)
  if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    message(FATAL_ERROR "PSEARCH_SANITIZE needs GCC or Clang")
  endif()
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_compile_options(-fno-pie)
    add_link_options(-no-pie)
  endif()
endif()

add_library(psearch_data INTERFACE)
target_include_directories(psearch_data INTERFACE include "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(psearch_data INTERFACE Threads::Threads)

if(PSEARCH_OPENMP)
  add_executable(main source/main.cpp)
  target_link_libraries(main PRIVATE OpenMP::OpenMP_CXX)
endif()

if(BUILD_TESTING)
  add_executable(test_budget tests/test_budget.cpp)
  target_link_libraries(test_budget PRIVATE psearch_data)
  add_test(NAME data.budget COMMAND test_budget)
endif()

add_library(psearch_core STATIC
  source/patterns.cpp
  source/io/geometry.cpp
  source/io/batch_reader.cpp
  source/algo/kmp.cpp
  source/algo/rabin_karp.cpp
  source/algo/aho_corasick.cpp
  source/algo/factory.cpp
  source/engine/seq.cpp
  source/bench.cpp
  source/results/output_tx.cpp
  source/results/match_writer.cpp
  source/results/merge.cpp
  source/results/report.cpp
)
target_link_libraries(psearch_core PUBLIC psearch_data)

add_library(psearch_session_seq STATIC source/cli.cpp source/engine/session.cpp)
target_compile_definitions(psearch_session_seq PRIVATE PSEARCH_SEQ_ONLY)
target_link_libraries(psearch_session_seq PUBLIC psearch_core)
if(PSEARCH_OPENMP)
  add_library(psearch_openmp STATIC source/engine/omp.cpp)
  target_link_libraries(psearch_openmp PRIVATE OpenMP::OpenMP_CXX psearch_data)
  add_library(psearch_session STATIC source/cli.cpp source/engine/session.cpp)
  target_link_libraries(psearch_session PUBLIC psearch_core PRIVATE psearch_openmp)
  add_executable(psearch-seq source/pattern_search.cpp)
  target_link_libraries(psearch-seq PRIVATE psearch_session_seq)
  install(TARGETS psearch-seq RUNTIME DESTINATION bin)
  set(PS_SEQ_TARGET psearch-seq)
else()
  add_library(psearch_session ALIAS psearch_session_seq)
  set(PS_SEQ_TARGET psearch)
endif()
add_executable(psearch source/pattern_search.cpp)
target_link_libraries(psearch PRIVATE psearch_session)
install(TARGETS psearch RUNTIME DESTINATION bin)

if(WIN32 AND MINGW)
  enable_language(RC)
  target_sources(psearch PRIVATE source/utf8.rc)
  if(TARGET psearch-seq)
    target_sources(psearch-seq PRIVATE source/utf8.rc)
  endif()
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
