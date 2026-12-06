# concepts-in-cpp — chapter 11: value categories, the smallest honest probe.
#
# Standalone build, mirroring every other chapter: its own CMakeLists.txt and
# its own build/. The compiler flags are owned here (the root project does not
# re-add them), so this chapter builds and tests on its own:
#
#   cmake -B build -G "Visual Studio 17 2022" -A x64
#   cmake --build build --config Release
#   ctest --test-dir build -C Release --output-on-failure
cmake_minimum_required(VERSION 3.20)
project(concepts_in_cpp_11 CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/std:c++latest /W4 /EHsc /permissive-)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

add_executable(demo11 main.cpp)
add_executable(test11 tests/test11.cpp)

enable_testing()
add_test(NAME test11 COMMAND test11)