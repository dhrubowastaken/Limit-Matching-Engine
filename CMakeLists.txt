cmake_minimum_required(VERSION 3.16)
project(LimitMatchingEngine
    VERSION   0.1.0
    LANGUAGES CXX
    DESCRIPTION "High-performance limit order matching engine"
)

# ─── Global Settings ──────────────────────────────────────────────────────────

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ─── Header-Only Library Target ──────────────────────────────────────────────

add_library(lme INTERFACE)
target_include_directories(lme INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(lme INTERFACE cxx_std_20)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(lme INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion
        -Wnon-virtual-dtor -Wold-style-cast -Wcast-align
        -Woverloaded-virtual -Wformat=2
    )

    # Release: aggressive optimisation for the target CPU
    set(CMAKE_CXX_FLAGS_RELEASE "-O3 -march=native -DNDEBUG")
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -g -march=native -DNDEBUG")
endif()

# Link libnuma (required for mbind/NUMA support)
find_library(NUMA_LIBRARY numa)
if(NUMA_LIBRARY)
    target_link_libraries(lme INTERFACE ${NUMA_LIBRARY})
else()
    message(WARNING "libnuma not found — NUMA binding will be unavailable")
endif()

add_library(lme::lme ALIAS lme)

# ─── Demo Binary ─────────────────────────────────────────────────────────────

add_executable(lme_demo src/main.cpp)
target_link_libraries(lme_demo PRIVATE lme::lme)

# ─── Unit Tests ──────────────────────────────────────────────────────────────

option(LME_BUILD_TESTS "Build the unit test suite" ON)

if(LME_BUILD_TESTS)
    enable_testing()
    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.14.0
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    add_executable(lme_tests tests/unit_tests.cpp)
    target_link_libraries(lme_tests PRIVATE lme::lme GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(lme_tests)
endif()

# ─── Optional: Benchmarks ────────────────────────────────────────────────────

option(LME_BUILD_BENCHMARKS "Build the benchmark suite" OFF)

if(LME_BUILD_BENCHMARKS)
    include(FetchContent)
    FetchContent_Declare(
        googlebenchmark
        GIT_REPOSITORY https://github.com/google/benchmark.git
        GIT_TAG        v1.8.3
    )
    set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googlebenchmark)

    add_executable(lme_bench benchmarks/bench_sweep.cpp)
    target_link_libraries(lme_bench PRIVATE lme::lme benchmark::benchmark_main)
endif()

# ─── Install ──────────────────────────────────────────────────────────────────

install(DIRECTORY include/lme DESTINATION include)
install(TARGETS lme_demo DESTINATION bin)
if(LME_BUILD_TESTS)
    install(TARGETS lme_tests DESTINATION bin)
endif()

