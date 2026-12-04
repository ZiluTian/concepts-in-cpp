cmake_minimum_required(VERSION 3.20)
project(concepts_in_cpp_06 CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/std:c++latest /W4 /EHsc /permissive-)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

add_executable(demo06 main.cpp)
add_executable(test06 tests/test06.cpp)
add_executable(test06b tests/test06b.cpp)

enable_testing()
add_test(NAME test06 COMMAND test06)
add_test(NAME test06b COMMAND test06b)
