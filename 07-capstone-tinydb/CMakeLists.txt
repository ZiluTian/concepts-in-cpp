cmake_minimum_required(VERSION 3.20)
project(concepts_in_cpp_07 CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/std:c++latest /W4 /EHsc /permissive-)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

add_executable(demo07 main.cpp)
add_executable(test07 tests/test07.cpp)

enable_testing()
add_test(NAME test07 COMMAND test07)
