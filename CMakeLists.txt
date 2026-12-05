cmake_minimum_required(VERSION 3.10)
project(containers VERSION 0.1.0 LANGUAGES CXX)

option(CTR_BUILD_TESTS "Build unit tests" ON)
option(CTR_BUILD_BENCH "Build benchmark" ON)
option(CTR_SANITIZE "Enable ASan and UBSan (GCC/Clang only)" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_library(ctr INTERFACE)
target_include_directories(ctr INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(ctr INTERFACE cxx_std_14)

function(ctr_configure target)
  target_link_libraries(${target} PRIVATE ctr)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    if(CTR_SANITIZE)
      target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
      target_link_libraries(${target} PRIVATE -fsanitize=address,undefined)
    endif()
  endif()
endfunction()

if(CTR_BUILD_TESTS)
  enable_testing()
  add_executable(ctr_tests
    tests/test_main.cpp
    tests/test_small_vector.cpp
    tests/test_ring_buffer.cpp
    tests/test_flat_hash_map.cpp
    tests/test_arena_pool.cpp)
  ctr_configure(ctr_tests)
  add_test(NAME ctr_tests COMMAND ctr_tests)
endif()

if(CTR_BUILD_BENCH)
  add_executable(bench_containers bench/bench_containers.cpp)
  ctr_configure(bench_containers)
endif()
