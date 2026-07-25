cmake_minimum_required(VERSION 3.25)
project(MiniDB VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler flags for our targets (not third-party dependencies)
set(MINIDB_WARN_FLAGS -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion -O3)

# FetchContent for modern dependencies
include(FetchContent)

# 1. spdlog (Logging framework using C++20 standard format)
set(SPDLOG_USE_STD_FORMAT ON CACHE BOOL "" FORCE)
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG v1.14.1
)
FetchContent_MakeAvailable(spdlog)

# 2. GoogleTest (Testing framework)
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
)
# For GTest, we set a variable to avoid overrides
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# 3. Google Benchmark (Benchmarking framework)
FetchContent_Declare(
    google_benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.8.3
)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(google_benchmark)

# Include directories
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

# Define Core Library Target
add_library(minidb_core
    src/utils/logger.cpp
    src/storage/disk_manager.cpp
    src/storage/slotted_page.cpp
    src/cache/replacer.cpp
    src/cache/buffer_pool_manager.cpp
)
target_link_libraries(minidb_core PUBLIC spdlog::spdlog)
target_compile_options(minidb_core PRIVATE ${MINIDB_WARN_FLAGS})

# Define Unit Test Executable
enable_testing()
add_executable(minidb_tests
    tests/storage/storage_test.cpp
    tests/cache/replacer_test.cpp
    tests/cache/buffer_pool_manager_test.cpp
)
target_link_libraries(minidb_tests PRIVATE minidb_core GTest::gtest_main)
target_compile_options(minidb_tests PRIVATE ${MINIDB_WARN_FLAGS})
add_test(NAME minidb_tests COMMAND minidb_tests)

# Define Benchmarks
add_executable(minidb_storage_benchmarks
    benchmark/storage/disk_manager_benchmark.cpp
)
target_link_libraries(minidb_storage_benchmarks PRIVATE minidb_core benchmark::benchmark)
target_compile_options(minidb_storage_benchmarks PRIVATE ${MINIDB_WARN_FLAGS})

add_executable(minidb_cache_benchmarks
    benchmark/cache/buffer_pool_manager_benchmark.cpp
)
target_link_libraries(minidb_cache_benchmarks PRIVATE minidb_core benchmark::benchmark)
target_compile_options(minidb_cache_benchmarks PRIVATE ${MINIDB_WARN_FLAGS})
