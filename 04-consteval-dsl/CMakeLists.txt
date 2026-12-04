cmake_minimum_required(VERSION 3.20)
project(concepts_in_cpp_04 CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/std:c++latest /W4 /EHsc /permissive-)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

add_executable(demo04 main.cpp)
add_executable(test04 tests/test04.cpp)

enable_testing()
add_test(NAME test04 COMMAND test04)
