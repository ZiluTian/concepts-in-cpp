# concepts-in-cpp — the whole book as one CMake project.
#
# Every chapter NN-*/ is ALSO fully standalone (its own CMakeLists.txt and its
# own build/). This root file exists so the entire book can be built and tested
# at once:
#
#   cmake -B build -G "Visual Studio 17 2022" -A x64
#   cmake --build build --config Release
#   ctest --test-dir build -C Release --output-on-failure
#
# Each chapter's demoNN.exe lands in build\<chapter>\Release\ and prints a guided,
# self-checking tour. Each chapter owns its compiler flags (see its CMakeLists),
# so the root deliberately does not re-add them.
cmake_minimum_required(VERSION 3.20)
project(concepts_in_cpp CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()

add_subdirectory(01-concepts-geometry)
add_subdirectory(02-ranges-stream)
add_subdirectory(03-coroutines-scheduler)
add_subdirectory(04-consteval-dsl)
add_subdirectory(05-expected-strong-types)
add_subdirectory(06-concurrency-lockfree)
add_subdirectory(07-capstone-tinydb)
add_subdirectory(08-resource-management)
add_subdirectory(09-core-cpp)
add_subdirectory(10-security-cwe)
add_subdirectory(11-value-categories)
