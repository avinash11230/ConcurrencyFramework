cmake_minimum_required(VERSION 3.17)
project(ConcurrencyFramework CXX)

# Use C++17 and turn on heavy optimizations for speed
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_BUILD_TYPE Release)
add_compile_options(-O3 -march=native)

# Automatically download Google Benchmark
include(FetchContent)
FetchContent_Declare(
  google_benchmark
  GIT_REPOSITORY https://github.com/google/benchmark.git
  GIT_TAG        v1.8.3
)
FetchContent_MakeAvailable(google_benchmark)

include_directories(include)

# We will create this file in Step 6
add_executable(pool_benchmarks benchmarks/main_benchmark.cpp)
target_link_libraries(pool_benchmarks PRIVATE benchmark::benchmark benchmark::benchmark_main pthread)