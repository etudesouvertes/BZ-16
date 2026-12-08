cmake_minimum_required(VERSION 3.22)
project(BZ16Engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (MSVC)
    add_compile_options(/utf-8 /W3 /O2 /arch:AVX2)
endif()

add_executable(refcheck tools/refcheck.cpp)
add_executable(bench tools/bench.cpp)
add_executable(render tools/render.cpp)
add_executable(bowmap tools/bowmap.cpp)
