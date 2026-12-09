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

# 有限要素法 (ステップ5-1): Eigen (MPL2 の部分のみ) と Spectra
set(BZ16_EXTERNAL ${CMAKE_CURRENT_SOURCE_DIR}/../external)
add_executable(femcheck tools/femcheck.cpp)
target_include_directories(femcheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include)
target_compile_definitions(femcheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(femcheck PRIVATE /bigobj)
endif()

# 描いた形の弓の簡易な地図 (ステップ5-2)
add_executable(custombow tools/custombow.cpp)
target_include_directories(custombow PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include)
target_compile_definitions(custombow PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(custombow PRIVATE /bigobj)
endif()

# 描いた形の差し替えの確認 (ステップ5-3a)
add_executable(customrender tools/customrender.cpp)
target_include_directories(customrender PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include)
target_compile_definitions(customrender PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(customrender PRIVATE /bigobj)
endif()
